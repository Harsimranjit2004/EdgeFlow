#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "buffer/buffer.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "pipeline/pipeline_internal.h"
#include "runtime/runtime_capabilities.h"
#include "scheduler/scheduler_tokens.h"
#include "session/session_manager.h"
#include "session/session_tokens.h"
#include "tensor/tensor_spec.h"
#include "tensor/tensor_validation.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct ef_pipeline_plan {
    unsigned char reserved;
};

namespace {

using edgeflow::pipeline::CompiledPlan;

class PlanStore final {
public:
    ef_pipeline_plan_t* add(std::shared_ptr<CompiledPlan> plan) {
        if (!plan) return nullptr;
        auto token = std::make_unique<ef_pipeline_plan>(ef_pipeline_plan{0});
        ef_pipeline_plan_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        plans_.emplace(key, std::move(plan));
        retired_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<CompiledPlan> get(const ef_pipeline_plan_t* key) const {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = plans_.find(const_cast<ef_pipeline_plan_t*>(key));
        return it == plans_.end() ? nullptr : it->second;
    }
    std::shared_ptr<CompiledPlan> take(ef_pipeline_plan_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = plans_.find(key);
        if (it == plans_.end()) return nullptr;
        auto plan = std::move(it->second);
        plans_.erase(it);
        return plan;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<ef_pipeline_plan_t*, std::shared_ptr<CompiledPlan>> plans_;
    std::vector<std::unique_ptr<ef_pipeline_plan>> retired_;
};

PlanStore& plan_store() {
    static PlanStore store;
    return store;
}

ef_status_t set_error(ef_status_t status, const std::string& message) {
    if (status != EF_OK) {
        edgeflow::error::set(status, message.empty() ? "pipeline operation failed" : message.c_str());
    }
    return status;
}

bool read_string(const char* data, size_t capacity, std::string* out) {
    if (out == nullptr || data == nullptr) return false;
    const void* end = std::memchr(data, '\0', capacity);
    if (end == nullptr) return false;
    *out = std::string(data);
    return true;
}

void fill_diagnostic(
    ef_pipeline_diagnostic_t* out,
    ef_status_t status,
    ef_pipeline_diagnostic_code_t code,
    const std::string& message,
    uint32_t node_id = 0,
    const std::string& witness = "") {
    if (out == nullptr) return;
    out->status = status;
    out->code = code;
    out->node_id = node_id;
    std::memset(out->message, 0, sizeof(out->message));
    std::memcpy(out->message, message.data(), std::min(message.size(), sizeof(out->message) - 1));
    std::memset(out->cycle_witness, 0, sizeof(out->cycle_witness));
    std::memcpy(out->cycle_witness, witness.data(),
                std::min(witness.size(), sizeof(out->cycle_witness) - 1));
}

ef_status_t convert_port(const ef_pipeline_port_t& port, edgeflow::pipeline::Port* out,
                         std::string* error) {
    if (port.struct_size < sizeof(ef_pipeline_port_t) ||
        port.struct_version != EF_PIPELINE_PORT_VERSION || port.flags != 0) {
        *error = "invalid port structure";
        return EF_INVALID_ARGUMENT;
    }
    if (port.direction != 1 && port.direction != 2) {
        *error = "port direction must be input(1) or output(2)";
        return EF_INVALID_ARGUMENT;
    }
    if (!read_string(port.port_id, sizeof port.port_id, &out->port_id)) {
        *error = "port_id is not terminated";
        return EF_INVALID_ARGUMENT;
    }
    out->is_input = port.direction == 1;
    out->spec.dtype = port.dtype;
    out->spec.rank = port.rank;
    if (port.rank == 0 || port.rank > EF_MAX_TENSOR_RANK) {
        *error = "port rank is out of range";
        return EF_INVALID_ARGUMENT;
    }
    out->spec.element_count = 1;
    const size_t element = edgeflow::pipeline::dtype_size(port.dtype);
    if (element == 0) {
        *error = "port dtype is unsupported";
        return EF_INVALID_ARGUMENT;
    }
    for (uint32_t d = 0; d < port.rank; ++d) {
        if (port.dims[d] == 0 || port.dims[d] > static_cast<uint64_t>(INT64_MAX)) {
            *error = "port dimensions must be positive";
            return EF_INVALID_ARGUMENT;
        }
        out->spec.shape[d] = static_cast<int64_t>(port.dims[d]);
        if (out->spec.element_count >
            std::numeric_limits<size_t>::max() / static_cast<size_t>(port.dims[d])) {
            *error = "port element count overflows";
            return EF_INVALID_ARGUMENT;
        }
        out->spec.element_count *= static_cast<size_t>(port.dims[d]);
    }
    if (out->spec.element_count > std::numeric_limits<size_t>::max() / element) {
        *error = "port byte count overflows";
        return EF_INVALID_ARGUMENT;
    }
    out->spec.byte_count = out->spec.element_count * element;
    return EF_OK;
}

ef_status_t convert_descriptor(
    const ef_pipeline_descriptor_t& descriptor,
    edgeflow::pipeline::Descriptor* out,
    ef_pipeline_diagnostic_t* diagnostic) {
    if (descriptor.struct_size < sizeof(ef_pipeline_descriptor_t) ||
        descriptor.struct_version != EF_PIPELINE_DESCRIPTOR_VERSION) {
        fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "invalid pipeline descriptor structure");
        return EF_INVALID_ARGUMENT;
    }
    if (!read_string(descriptor.pipeline_id, sizeof descriptor.pipeline_id, &out->pipeline_id)) {
        fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "pipeline_id is not terminated");
        return EF_INVALID_ARGUMENT;
    }
    out->pipeline_version = descriptor.pipeline_version;
    out->schema_version = descriptor.schema_version;
    out->flags = descriptor.flags;
    out->failure_policy =
        static_cast<edgeflow::pipeline::FailurePolicy>(descriptor.failure_policy);
    if ((descriptor.node_count > 0 && descriptor.nodes == nullptr) ||
        descriptor.node_count > EF_PIPELINE_MAX_NODES ||
        (descriptor.edge_count > 0 && descriptor.edges == nullptr) ||
        descriptor.edge_count > EF_PIPELINE_MAX_EDGES ||
        (descriptor.output_count > 0 && descriptor.outputs == nullptr) ||
        descriptor.output_count > EF_PIPELINE_MAX_OUTPUTS) {
        fill_diagnostic(diagnostic, EF_QUOTA, EF_PIPELINE_DIAG_OVERSIZED_GRAPH,
                        "descriptor arrays are null or above graph limits");
        return EF_QUOTA;
    }
    if (descriptor.metadata_size > EF_PIPELINE_MAX_METADATA_BYTES ||
        (descriptor.metadata_size > 0 && descriptor.metadata == nullptr)) {
        fill_diagnostic(diagnostic, EF_QUOTA, EF_PIPELINE_DIAG_OVERSIZED_GRAPH,
                        "metadata is null or exceeds byte limit");
        return EF_QUOTA;
    }
    if (descriptor.metadata_size > 0) {
        const auto* bytes = static_cast<const unsigned char*>(descriptor.metadata);
        out->metadata.assign(bytes, bytes + descriptor.metadata_size);
    }
    std::string error;
    for (uint32_t i = 0; i < descriptor.node_count; ++i) {
        const ef_pipeline_node_t& node = descriptor.nodes[i];
        if (node.struct_size < sizeof(ef_pipeline_node_t) ||
            node.struct_version != EF_PIPELINE_NODE_VERSION || node.flags != 0) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "invalid node structure", node.node_id);
            return EF_INVALID_ARGUMENT;
        }
        if (node.port_count == 0 || node.port_count > EF_PIPELINE_MAX_PORTS_PER_NODE ||
            node.ports == nullptr) {
            fill_diagnostic(diagnostic, EF_QUOTA, EF_PIPELINE_DIAG_OVERSIZED_GRAPH,
                            "node ports are null or above limit", node.node_id);
            return EF_QUOTA;
        }
        edgeflow::pipeline::Node converted;
        converted.node_id = node.node_id;
        if (!read_string(node.name, sizeof node.name, &converted.name) ||
            !read_string(node.model_id, sizeof node.model_id, &converted.model.model_id) ||
            !read_string(node.variant, sizeof node.variant, &converted.model.variant) ||
            !read_string(node.manifest_digest, sizeof node.manifest_digest,
                         &converted.model.manifest_digest) ||
            !read_string(node.op_name, sizeof node.op_name, &converted.op_name)) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "node string field is not terminated", node.node_id);
            return EF_INVALID_ARGUMENT;
        }
        converted.kind = static_cast<edgeflow::pipeline::NodeKind>(node.kind);
        converted.failure_policy =
            static_cast<edgeflow::pipeline::FailurePolicy>(node.failure_policy);
        converted.aggregation_policy =
            static_cast<edgeflow::pipeline::AggregationPolicy>(node.aggregation_policy);
        converted.task_class = node.task_class;
        converted.priority = node.priority;
        converted.deadline_offset_ns = node.deadline_offset_ns;
        converted.resource_estimate_bytes = node.resource_estimate_bytes;
        converted.model.version = static_cast<int64_t>(node.model_version);
        converted.param_count = node.param_count;
        for (uint32_t p = 0; p < EF_PIPELINE_MAX_PARAMS; ++p) converted.params[p] = node.params[p];
        for (uint32_t p = 0; p < node.port_count; ++p) {
            edgeflow::pipeline::Port port;
            if (convert_port(node.ports[p], &port, &error) != EF_OK) {
                fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT,
                                EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, error, node.node_id);
                return EF_INVALID_ARGUMENT;
            }
            converted.ports.push_back(std::move(port));
        }
        out->nodes.push_back(std::move(converted));
    }
    for (uint32_t i = 0; i < descriptor.edge_count; ++i) {
        const ef_pipeline_edge_t& edge = descriptor.edges[i];
        if (edge.struct_size < sizeof(ef_pipeline_edge_t) ||
            edge.struct_version != EF_PIPELINE_EDGE_VERSION || edge.flags != 0) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "invalid edge structure");
            return EF_INVALID_ARGUMENT;
        }
        edgeflow::pipeline::Edge converted;
        converted.from_node = edge.from_node;
        converted.to_node = edge.to_node;
        if (!read_string(edge.from_port, sizeof edge.from_port, &converted.from_port) ||
            !read_string(edge.to_port, sizeof edge.to_port, &converted.to_port)) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "edge port string is not terminated");
            return EF_INVALID_ARGUMENT;
        }
        converted.kind = static_cast<edgeflow::pipeline::EdgeKind>(edge.kind);
        converted.condition = static_cast<edgeflow::pipeline::Condition>(edge.condition);
        out->edges.push_back(std::move(converted));
    }
    for (uint32_t i = 0; i < descriptor.output_count; ++i) {
        const ef_pipeline_graph_output_t& output = descriptor.outputs[i];
        if (output.struct_size < sizeof(ef_pipeline_graph_output_t) ||
            output.struct_version != EF_PIPELINE_OUTPUT_VERSION || output.flags != 0) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_OUTPUT_INVALID,
                            "invalid graph output structure", output.node_id);
            return EF_INVALID_ARGUMENT;
        }
        edgeflow::pipeline::OutputRef ref;
        ref.node_id = output.node_id;
        if (!read_string(output.port_id, sizeof output.port_id, &ref.port_id)) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_OUTPUT_INVALID,
                            "output port_id is not terminated", output.node_id);
            return EF_INVALID_ARGUMENT;
        }
        out->outputs.push_back(std::move(ref));
    }
    return EF_OK;
}

ef_status_t convert_compile_inputs(
    const ef_pipeline_compile_inputs_t& inputs,
    edgeflow::pipeline::CompileContext* out,
    ef_pipeline_diagnostic_t* diagnostic) {
    if (inputs.struct_size < sizeof(ef_pipeline_compile_inputs_t) ||
        inputs.struct_version != EF_PIPELINE_COMPILE_INPUTS_VERSION || inputs.flags != 0) {
        fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "invalid compile inputs structure");
        return EF_INVALID_ARGUMENT;
    }
    if (inputs.resource_limit_bytes == 0) {
        fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "resource_limit_bytes must be positive");
        return EF_INVALID_ARGUMENT;
    }
    out->resource_limit_bytes = inputs.resource_limit_bytes;
    if (inputs.capabilities != nullptr) {
        std::string error;
        const ef_status_t status =
            edgeflow::runtime::validate_capabilities(*inputs.capabilities, true, &error);
        if (status != EF_OK) {
            fill_diagnostic(diagnostic, status, EF_PIPELINE_DIAG_MODEL_STALE,
                            "capabilities snapshot is invalid or has no canonical key: " + error);
            return status;
        }
        out->has_capabilities = true;
        out->runtime_id = inputs.capabilities->runtime_id;
        out->runtime_version = inputs.capabilities->runtime_version;
        out->runtime_build = inputs.capabilities->build_id;
        out->capability_snapshot_key = inputs.capabilities->snapshot_key;
    }
    if (inputs.model_fact_count > EF_PIPELINE_MAX_NODES ||
        (inputs.model_fact_count > 0 && inputs.model_facts == nullptr)) {
        fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "model facts array is null or above limit");
        return EF_INVALID_ARGUMENT;
    }
    for (uint32_t i = 0; i < inputs.model_fact_count; ++i) {
        const ef_pipeline_model_fact_t& fact = inputs.model_facts[i];
        if (fact.struct_size < sizeof(ef_pipeline_model_fact_t) ||
            fact.struct_version != EF_PIPELINE_MODEL_FACT_VERSION || fact.flags != 0) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_MODEL_PIN_INVALID,
                            "invalid model fact structure");
            return EF_INVALID_ARGUMENT;
        }
        edgeflow::pipeline::ModelFact converted;
        if (!read_string(fact.model_id, sizeof fact.model_id, &converted.pin.model_id) ||
            !read_string(fact.variant, sizeof fact.variant, &converted.pin.variant) ||
            !read_string(fact.manifest_digest, sizeof fact.manifest_digest,
                         &converted.pin.manifest_digest) ||
            !read_string(fact.runtime_id, sizeof fact.runtime_id, &converted.pin.runtime_id) ||
            !read_string(fact.runtime_version, sizeof fact.runtime_version,
                         &converted.pin.runtime_version) ||
            !read_string(fact.runtime_build_id, sizeof fact.runtime_build_id,
                         &converted.pin.runtime_build) ||
            !read_string(fact.capability_snapshot_key, sizeof fact.capability_snapshot_key,
                         &converted.pin.capability_snapshot_key)) {
            fill_diagnostic(diagnostic, EF_INVALID_ARGUMENT, EF_PIPELINE_DIAG_MODEL_PIN_INVALID,
                            "model fact string field is not terminated");
            return EF_INVALID_ARGUMENT;
        }
        converted.pin.version = fact.model_version;
        converted.trusted = fact.trusted;
        converted.compatible = fact.compatible;
        converted.stale = fact.stale;
        out->model_facts.push_back(std::move(converted));
    }
    return EF_OK;
}

std::string pin_key(const edgeflow::pipeline::ModelPin& pin) {
    return pin.model_id + "|" + std::to_string(pin.version) + "|" + pin.variant + "|" +
           pin.manifest_digest;
}

class PublicModelExecutor final : public edgeflow::pipeline::PipelineModelExecutor {
public:
    void add(const std::string& key, std::shared_ptr<edgeflow::session::Session> session) {
        sessions_[key] = std::move(session);
    }
    ef_status_t execute(
        const Request& request,
        std::shared_ptr<edgeflow::Buffer>* out_output,
        edgeflow::TensorSpec* out_spec,
        std::string* error) override {
        const auto it = sessions_.find(pin_key(request.pin));
        if (it == sessions_.end()) {
            if (error) *error = "no session bound to pinned model identity";
            return EF_NOT_FOUND;
        }
        std::shared_ptr<edgeflow::Buffer> output;
        const ef_status_t status =
            it->second->execute(request.input_spec, *request.input, &output, error);
        if (status != EF_OK) return status;
        if (out_spec) {
            edgeflow::TensorSpec spec;
            std::string spec_error;
            if (it->second->output_spec(&spec, &spec_error) == EF_OK) *out_spec = spec;
        }
        if (out_output) *out_output = std::move(output);
        return EF_OK;
    }

private:
    std::unordered_map<std::string, std::shared_ptr<edgeflow::session::Session>> sessions_;
};

}  // namespace

extern "C" EF_API ef_status_t ef_pipeline_compile(
    const ef_pipeline_descriptor_t* descriptor,
    const ef_pipeline_compile_inputs_t* inputs,
    ef_pipeline_plan_t** out_plan,
    ef_pipeline_diagnostic_t* out_diagnostic) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_diagnostic != nullptr) {
            std::memset(out_diagnostic, 0, sizeof(*out_diagnostic));
            out_diagnostic->struct_size = sizeof(*out_diagnostic);
            out_diagnostic->struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
            out_diagnostic->status = EF_OK;
            out_diagnostic->code = EF_PIPELINE_DIAG_OK;
        }
        if (out_plan == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Pipeline plan output pointer is null");
        }
        *out_plan = nullptr;
        if (descriptor == nullptr) {
            fill_diagnostic(out_diagnostic, EF_INVALID_ARGUMENT,
                            EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "descriptor is null");
            return set_error(EF_INVALID_ARGUMENT, "Pipeline descriptor is null");
        }
        if (inputs == nullptr) {
            fill_diagnostic(out_diagnostic, EF_INVALID_ARGUMENT,
                            EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "compile inputs is null");
            return set_error(EF_INVALID_ARGUMENT, "Pipeline compile inputs are null");
        }
        edgeflow::pipeline::Descriptor converted;
        ef_status_t status = convert_descriptor(*descriptor, &converted, out_diagnostic);
        if (status != EF_OK) return set_error(status, "Pipeline descriptor conversion failed");
        edgeflow::pipeline::CompileContext context;
        status = convert_compile_inputs(*inputs, &context, out_diagnostic);
        if (status != EF_OK) return set_error(status, "Pipeline compile inputs conversion failed");
        auto compiled = edgeflow::pipeline::compile_pipeline(converted, context);
        if (compiled.status != EF_OK) {
            fill_diagnostic(out_diagnostic, compiled.status, compiled.diagnostic.code,
                            compiled.diagnostic.message, compiled.diagnostic.node_id,
                            compiled.diagnostic.cycle_witness);
            return set_error(compiled.status, compiled.diagnostic.message);
        }
        ef_pipeline_plan_t* handle = plan_store().add(compiled.plan);
        if (handle == nullptr) {
            fill_diagnostic(out_diagnostic, EF_INTERNAL_ERROR, EF_PIPELINE_DIAG_INTERNAL,
                            "plan registration failed");
            return set_error(EF_INTERNAL_ERROR, "Pipeline plan registration failed");
        }
        *out_plan = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_pipeline_plan_digest(
    const ef_pipeline_plan_t* plan,
    char out_digest[EF_MODEL_DIGEST_HEX + 1]) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_digest == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Digest output is null");
        }
        if (plan == nullptr) return set_error(EF_INVALID_HANDLE, "Plan handle is null");
        auto compiled = plan_store().get(plan);
        if (!compiled) return set_error(EF_INVALID_HANDLE, "Invalid or released plan handle");
        std::memcpy(out_digest, compiled->digest.data(), compiled->digest.size());
        out_digest[compiled->digest.size()] = '\0';
        return EF_OK;
    });
}

extern "C" EF_API void ef_pipeline_plan_destroy(ef_pipeline_plan_t* plan) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (plan == nullptr) return EF_OK;
        auto compiled = plan_store().take(plan);
        if (!compiled) return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid plan handle");
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_pipeline_run(
    const ef_pipeline_plan_t* plan,
    const ef_pipeline_run_options_t* options,
    ef_pipeline_result_t* out_result) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (plan == nullptr) return set_error(EF_INVALID_HANDLE, "Plan handle is null");
        auto compiled = plan_store().get(plan);
        if (!compiled) return set_error(EF_INVALID_HANDLE, "Invalid or released plan handle");
        if (options == nullptr || options->struct_size < sizeof(ef_pipeline_run_options_t) ||
            options->struct_version != EF_PIPELINE_RUN_OPTIONS_VERSION || options->flags != 0) {
            return set_error(EF_INVALID_ARGUMENT, "Run options are null or invalid");
        }
        if (out_result == nullptr || out_result->struct_size < sizeof(ef_pipeline_result_t) ||
            out_result->struct_version != EF_PIPELINE_RESULT_VERSION) {
            return set_error(EF_INVALID_ARGUMENT, "Result output is null or invalid");
        }
        if (out_result->node_status_capacity < compiled->nodes.size() ||
            (compiled->nodes.size() > 0 && out_result->node_statuses == nullptr)) {
            return set_error(EF_INVALID_ARGUMENT, "node_statuses array is null or too small");
        }
        if (out_result->output_capacity < compiled->outputs.size() ||
            (compiled->outputs.size() > 0 && out_result->output_bufs == nullptr)) {
            return set_error(EF_INVALID_ARGUMENT, "output_bufs array is null or too small");
        }
        if (options->scheduler == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Run options require the global M5 scheduler");
        }
        auto scheduler_shared = edgeflow::scheduler::acquire_scheduler(options->scheduler);
        if (!scheduler_shared) {
            return set_error(EF_INVALID_HANDLE, "Invalid or released scheduler handle");
        }
        if (options->max_inflight_nodes > EF_PIPELINE_MAX_NODES ||
            options->input_count > EF_PIPELINE_MAX_INPUT_BINDINGS ||
            options->session_count > EF_PIPELINE_MAX_SESSION_BINDINGS) {
            return set_error(EF_QUOTA, "Run option count exceeds graph limits");
        }
        std::memset(out_result->plan_digest, 0, sizeof(out_result->plan_digest));
        std::memcpy(out_result->plan_digest, compiled->digest.data(), compiled->digest.size());
        out_result->plan_digest[compiled->digest.size()] = '\0';
        out_result->node_status_count = 0;
        out_result->output_count = 0;
        for (uint32_t i = 0; i < compiled->outputs.size(); ++i) {
            out_result->output_bufs[i] = nullptr;
        }

        edgeflow::pipeline::RunOptions run_options;
        run_options.scheduler =
            std::make_shared<edgeflow::pipeline::M5PipelineScheduler>(scheduler_shared);
        run_options.deadline_offset_ns = options->deadline_offset_ns;
        run_options.max_inflight_nodes =
            options->max_inflight_nodes == 0 ? 4 : options->max_inflight_nodes;
        run_options.max_live_intermediate_bytes = options->max_live_intermediate_bytes;
        run_options.max_live_values = options->max_live_values;

        if (options->input_count > 0 && options->inputs == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "inputs array is null");
        }
        for (uint32_t i = 0; i < options->input_count; ++i) {
            const ef_pipeline_input_binding_t& binding = options->inputs[i];
            if (binding.struct_size < sizeof(ef_pipeline_input_binding_t) ||
                binding.struct_version != EF_PIPELINE_INPUT_BINDING_VERSION ||
                binding.flags != 0 || binding.input == nullptr) {
                return set_error(EF_INVALID_ARGUMENT, "invalid input binding structure");
            }
            std::string port_id;
            if (!read_string(binding.port_id, sizeof binding.port_id, &port_id)) {
                return set_error(EF_INVALID_ARGUMENT, "input binding port_id is not terminated");
            }
            edgeflow::TensorSpec parsed;
            const ef_status_t validation =
                edgeflow::validate_tensor_desc(binding.input, parsed);
            if (validation != EF_OK) return validation;
            auto buffer = edgeflow::Buffer::copy_from(binding.input->data, parsed.byte_count);
            run_options.inputs.push_back(
                {{binding.node_id, port_id}, {parsed, std::move(buffer)}});
        }

        auto model_executor = std::make_shared<PublicModelExecutor>();
        std::map<std::string, std::shared_ptr<edgeflow::session::Session>> bound_sessions;
        if (options->session_count > 0 && options->sessions == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "sessions array is null");
        }
        for (uint32_t i = 0; i < options->session_count; ++i) {
            const ef_pipeline_session_binding_t& binding = options->sessions[i];
            if (binding.struct_size < sizeof(ef_pipeline_session_binding_t) ||
                binding.struct_version != EF_PIPELINE_SESSION_BINDING_VERSION ||
                binding.flags != 0 || binding.session == nullptr) {
                return set_error(EF_INVALID_ARGUMENT, "invalid session binding structure");
            }
            edgeflow::pipeline::ModelPin pin;
            if (!read_string(binding.model_id, sizeof binding.model_id, &pin.model_id) ||
                !read_string(binding.variant, sizeof binding.variant, &pin.variant) ||
                !read_string(binding.manifest_digest, sizeof binding.manifest_digest,
                             &pin.manifest_digest)) {
                return set_error(EF_INVALID_ARGUMENT, "session binding string is not terminated");
            }
            pin.version = static_cast<int64_t>(binding.model_version);
            const std::string key = pin_key(pin);
            if (bound_sessions.find(key) != bound_sessions.end()) {
                return set_error(EF_INVALID_ARGUMENT, "duplicate session binding for model pin");
            }
            auto session = edgeflow::session::acquire_session(binding.session);
            if (!session) return set_error(EF_INVALID_HANDLE, "Invalid or released session handle");
            bound_sessions[key] = session;
            model_executor->add(key, session);
        }
        // Preflight: every MODEL node must have an exact session binding whose
        // M4 session input/output contracts match the declared node ports.
        bool has_model = false;
        for (const auto& node : compiled->nodes) {
            if (node.kind != edgeflow::pipeline::NodeKind::Model) continue;
            has_model = true;
            const auto it = bound_sessions.find(pin_key(node.model));
            if (it == bound_sessions.end()) {
                return set_error(EF_NOT_FOUND,
                                 "missing session binding for pinned model node");
            }
            edgeflow::TensorSpec session_in;
            edgeflow::TensorSpec session_out;
            std::string spec_error;
            if (it->second->input_spec(&session_in, &spec_error) != EF_OK ||
                it->second->output_spec(&session_out, &spec_error) != EF_OK) {
                return set_error(EF_INVALID_STATE,
                                 "bound session contract is not ready: " + spec_error);
            }
            if (!edgeflow::tensor_specs_match(node.inputs[0].spec, session_in) ||
                !edgeflow::tensor_specs_match(node.outputs[0].spec, session_out)) {
                return set_error(EF_INVALID_ARGUMENT,
                                 "session tensor contract does not match graph model ports");
            }
        }
        if (has_model) run_options.model_executor = model_executor;

        edgeflow::pipeline::PipelineRun run(*compiled, std::move(run_options));
        std::string validation_error;
        const ef_status_t validation = run.validate(&validation_error);
        if (validation != EF_OK) {
            return set_error(validation, "Pipeline input binding validation failed: " +
                                             validation_error);
        }
        const edgeflow::pipeline::RunOutcome outcome = run.execute();
        for (size_t i = 0; i < outcome.node_statuses.size(); ++i) {
            out_result->node_statuses[i] = outcome.node_statuses[i];
        }
        out_result->node_status_count = static_cast<uint32_t>(outcome.node_statuses.size());
        for (size_t i = 0; i < outcome.outputs.size(); ++i) {
            if (outcome.outputs[i]) {
                ef_buf_t* handle = edgeflow::api::register_buffer(outcome.outputs[i]);
                if (handle == nullptr) {
                    for (size_t j = 0; j < i; ++j) {
                        if (out_result->output_bufs[j] != nullptr) {
                            edgeflow::api::release_buffer(out_result->output_bufs[j]);
                            out_result->output_bufs[j] = nullptr;
                        }
                    }
                    return set_error(EF_INTERNAL_ERROR, "Pipeline output registration failed");
                }
                out_result->output_bufs[i] = handle;
            }
        }
        out_result->output_count = static_cast<uint32_t>(outcome.outputs.size());
        out_result->run_status = outcome.run_status;
        out_result->result_status = outcome.result_status;
        std::memset(out_result->reason, 0, sizeof(out_result->reason));
        std::memcpy(out_result->reason, outcome.reason.data(),
                    std::min(outcome.reason.size(), sizeof(out_result->reason) - 1));
        ef_status_t return_code = EF_OK;
        switch (outcome.run_status) {
            case EF_PIPELINE_RUN_COMPLETED:
            case EF_PIPELINE_RUN_PARTIAL_SUCCESS:
            case EF_PIPELINE_RUN_SKIPPED:
                return_code = EF_OK;
                break;
            case EF_PIPELINE_RUN_FAILED:
                return_code =
                    outcome.result_status == EF_OK ? EF_RUNTIME_ERROR : outcome.result_status;
                break;
            case EF_PIPELINE_RUN_CANCELLED: return_code = EF_CANCELLED; break;
            case EF_PIPELINE_RUN_DEADLINE_EXCEEDED: return_code = EF_TIMEOUT; break;
            default: return_code = EF_RUNTIME_ERROR; break;
        }
        if (return_code != EF_OK) {
            return set_error(return_code, outcome.reason.empty() ? "Pipeline run failed"
                                                                 : outcome.reason);
        }
        return EF_OK;
    });
}
