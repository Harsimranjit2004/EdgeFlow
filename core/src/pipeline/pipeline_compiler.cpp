#include "pipeline/pipeline_internal.h"

#include "model/sha256.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <tuple>

namespace edgeflow::pipeline {
namespace {

bool is_hex64(const std::string& s) {
    if (s.size() != EF_MODEL_DIGEST_HEX) return false;
    for (unsigned char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

bool printable(const std::string& s, size_t max_len, bool allow_empty) {
    if (s.size() > max_len) return false;
    if (s.empty()) return allow_empty;
    for (unsigned char c : s) {
        if (c < 0x20 || c >= 0x7f) return false;
    }
    return true;
}

bool spec_equal(const TensorSpec& a, const TensorSpec& b) {
    return tensor_specs_match(a, b);
}

ef_status_t status_for_diag(ef_pipeline_diagnostic_code_t code) {
    switch (code) {
        case EF_PIPELINE_DIAG_OK: return EF_OK;
        case EF_PIPELINE_DIAG_UNKNOWN_SCHEMA:
        case EF_PIPELINE_DIAG_UNSUPPORTED_NODE_KIND:
        case EF_PIPELINE_DIAG_UNSUPPORTED_OPERATION:
            return EF_NOT_SUPPORTED;
        case EF_PIPELINE_DIAG_OVERSIZED_GRAPH:
        case EF_PIPELINE_DIAG_RESOURCE_OVER_BOUND:
            return EF_QUOTA;
        case EF_PIPELINE_DIAG_MODEL_NOT_TRUSTED: return EF_UNTRUSTED;
        case EF_PIPELINE_DIAG_MODEL_INCOMPATIBLE: return EF_NOT_SUPPORTED;
        case EF_PIPELINE_DIAG_MODEL_STALE: return EF_STALE;
        default: return EF_INVALID_ARGUMENT;
    }
}

CompileResult fail(CompileResult result, ef_pipeline_diagnostic_code_t code,
                   const std::string& message, uint32_t node_id = 0,
                   const std::string& witness = "") {
    result.status = status_for_diag(code);
    result.diagnostic.status = result.status;
    result.diagnostic.code = code;
    result.diagnostic.message = message;
    result.diagnostic.node_id = node_id;
    result.diagnostic.cycle_witness = witness;
    result.plan.reset();
    return result;
}

struct PortInfo {
    std::string id;
    bool input = true;
    TensorSpec spec;
};

std::string serialize_node(const PlanNode& node) {
    std::ostringstream out;
    out << "node=" << node.node_id << '|' << static_cast<int>(node.kind) << '|' << static_cast<int>(node.effective_failure_policy)
        << '|' << static_cast<int>(node.aggregation_policy) << '|' << node.task_class << '|' << node.priority
        << '|' << node.deadline_offset_ns << '|' << node.resource_estimate_bytes << '|'
        << node.model.model_id << '|' << node.model.version << '|' << node.model.variant << '|'
        << node.model.manifest_digest << '|' << node.model.runtime_id << '|'
        << node.model.runtime_version << '|' << node.model.runtime_build << '|'
        << node.model.capability_snapshot_key << '|' << node.op_name << '|' << node.param_count;
    for (uint32_t i = 0; i < node.param_count && i < EF_PIPELINE_MAX_PARAMS; ++i) {
        out << '|' << std::hexfloat << node.params[i];
    }
    out << std::defaultfloat << "|in:";
    for (const auto& port : node.inputs) {
        out << port.port_id << ':' << static_cast<int>(port.dtype) << ':' << port.spec.rank;
        for (uint32_t d = 0; d < port.spec.rank; ++d) out << ',' << port.spec.shape[d];
        out << ';';
    }
    out << "|out:";
    for (const auto& port : node.outputs) {
        out << port.port_id << ':' << static_cast<int>(port.dtype) << ':' << port.spec.rank;
        for (uint32_t d = 0; d < port.spec.rank; ++d) out << ',' << port.spec.shape[d];
        out << ';';
    }
    return out.str();
}

std::string serialize_edge(const PlanEdge& edge) {
    std::ostringstream out;
    out << "edge=" << static_cast<int>(edge.kind) << '|' << static_cast<int>(edge.condition) << '|' << edge.from_node << '|'
        << edge.from_port_index << '|' << edge.to_node << '|' << edge.to_port_index;
    return out.str();
}

}  // namespace

uint64_t value_key(uint32_t node_id, size_t port_index) {
    return (static_cast<uint64_t>(node_id) << 32) | static_cast<uint32_t>(port_index);
}

size_t dtype_size(ef_dtype_t dtype) {
    switch (dtype) {
        case EF_DTYPE_FLOAT32: return 4;
        case EF_DTYPE_INT32: return 4;
        case EF_DTYPE_BOOL: return 1;
        case EF_DTYPE_INT64: return 8;
        case EF_DTYPE_FLOAT16: return 2;
        case EF_DTYPE_INT8:
        case EF_DTYPE_UINT8: return 1;
        default: return 0;
    }
}

TensorSpec make_spec(ef_dtype_t dtype, uint32_t rank, const uint64_t* dims) {
    TensorSpec spec;
    spec.dtype = dtype;
    spec.rank = rank;
    spec.element_count = 1;
    spec.byte_count = 0;
    const size_t element = dtype_size(dtype);
    if (rank > EF_MAX_TENSOR_RANK || element == 0) return spec;
    for (uint32_t i = 0; i < rank; ++i) {
        spec.shape[i] = static_cast<int64_t>(dims[i]);
        spec.strides[i] = spec.element_count;
        spec.element_count *= static_cast<size_t>(dims[i]);
    }
    spec.byte_count = spec.element_count * element;
    return spec;
}

std::string spec_digest(const TensorSpec& spec) {
    std::ostringstream out;
    out << static_cast<int>(spec.dtype) << '|' << spec.rank;
    for (uint32_t i = 0; i < spec.rank; ++i) out << '|' << spec.shape[i];
    out << '|' << spec.byte_count;
    model::Sha256 hash;
    const std::string text = out.str();
    hash.update(text.data(), text.size());
    return hash.hex_digest();
}

std::string plan_canonical_text(const CompiledPlan& plan) {
    std::ostringstream out;
    out << "edgeflow.pipeline.graph.v1\n";
    out << "schema=" << plan.descriptor.schema_version << '\n';
    out << "pipeline_id=" << plan.descriptor.pipeline_id << '\n';
    out << "pipeline_version=" << plan.descriptor.pipeline_version << '\n';
    out << "failure_policy=" << static_cast<int>(plan.descriptor.failure_policy) << '\n';
    out << "resource_total=" << plan.total_resource_estimate << '\n';
    if (plan.descriptor.metadata.empty()) {
        out << "metadata_sha256=\n";
    } else {
        model::Sha256 mh;
        mh.update(plan.descriptor.metadata.data(), plan.descriptor.metadata.size());
        out << "metadata_sha256=" << mh.hex_digest() << "|bytes="
            << plan.descriptor.metadata.size() << '\n';
    }
    out << "nodes=" << plan.nodes.size() << '\n';
    for (const auto& node : plan.nodes) out << serialize_node(node) << '\n';
    out << "edges=" << plan.edges.size() << '\n';
    for (const auto& edge : plan.edges) out << serialize_edge(edge) << '\n';
    out << "outputs=" << plan.outputs.size() << '\n';
    for (const auto& output : plan.outputs) {
        out << "output=" << output.node_id << '|' << output.port_id << '\n';
    }
    return out.str();
}

CompileResult compile_pipeline(const Descriptor& descriptor, const CompileContext& context) {
    CompileResult result;
    // 1. Bounded descriptor envelope.
    if (descriptor.schema_version != EF_PIPELINE_SCHEMA_VERSION) {
        return fail(result, EF_PIPELINE_DIAG_UNKNOWN_SCHEMA, "unsupported pipeline schema version");
    }
    if (descriptor.flags != 0 || !printable(descriptor.pipeline_id, EF_PIPELINE_ID_MAX, false) ||
        descriptor.pipeline_version == 0) {
        return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                    "invalid pipeline identity/version or flags");
    }
    const int graph_failure = static_cast<int>(descriptor.failure_policy);
    if (graph_failure < EF_PIPELINE_FAILURE_FAIL_FAST ||
        graph_failure > EF_PIPELINE_FAILURE_TOLERATE) {
        return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "invalid graph failure policy");
    }
    if (descriptor.metadata.size() > EF_PIPELINE_MAX_METADATA_BYTES) {
        return fail(result, EF_PIPELINE_DIAG_OVERSIZED_GRAPH, "metadata exceeds byte limit");
    }
    if (descriptor.nodes.empty() || descriptor.nodes.size() > EF_PIPELINE_MAX_NODES) {
        return fail(result, EF_PIPELINE_DIAG_OVERSIZED_GRAPH, "node count is zero or above limit");
    }
    if (descriptor.edges.size() > EF_PIPELINE_MAX_EDGES) {
        return fail(result, EF_PIPELINE_DIAG_OVERSIZED_GRAPH, "edge count is above limit");
    }
    if (descriptor.outputs.empty() || descriptor.outputs.size() > EF_PIPELINE_MAX_OUTPUTS) {
        return fail(result, EF_PIPELINE_DIAG_OUTPUT_INVALID, "output list is empty or above limit");
    }
    if (context.resource_limit_bytes == 0) {
        return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                    "resource_limit_bytes must be positive");
    }

    // 2. Nodes/ports/op allowlist/model pin shape.
    std::map<uint32_t, size_t> desc_index_by_id;
    std::vector<std::map<std::string, size_t>> input_port_index(descriptor.nodes.size());
    std::vector<std::map<std::string, size_t>> output_port_index(descriptor.nodes.size());
    std::vector<ModelPin> resolved_model_pins(descriptor.nodes.size());
    uint64_t total_ports = 0;
    uint64_t total_resource = 0;
    for (size_t i = 0; i < descriptor.nodes.size(); ++i) {
        const Node& node = descriptor.nodes[i];
        if (node.node_id == 0) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "node_id must be nonzero");
        }
        if (!desc_index_by_id.emplace(node.node_id, i).second) {
            return fail(result, EF_PIPELINE_DIAG_DUPLICATE_NODE, "duplicate node_id", node.node_id);
        }
        if (!printable(node.name, EF_PIPELINE_NAME_MAX, true)) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "node name is invalid",
                        node.node_id);
        }
        const int kind = static_cast<int>(node.kind);
        if (kind < EF_PIPELINE_NODE_MODEL || kind > EF_PIPELINE_NODE_AGGREGATE) {
            return fail(result, EF_PIPELINE_DIAG_UNSUPPORTED_NODE_KIND, "unsupported node kind",
                        node.node_id);
        }
        const int failure = static_cast<int>(node.failure_policy);
        if (failure < EF_PIPELINE_FAILURE_INHERIT || failure > EF_PIPELINE_FAILURE_TOLERATE) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "invalid node failure policy",
                        node.node_id);
        }
        if (node.task_class < EF_TASK_CLASS_BACKGROUND || node.task_class > EF_TASK_CLASS_SYSTEM) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "invalid task class",
                        node.node_id);
        }
        if (node.priority < 0 || node.priority > 31) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "priority must be 0..31",
                        node.node_id);
        }
        if (node.ports.empty() || node.ports.size() > EF_PIPELINE_MAX_PORTS_PER_NODE) {
            return fail(result, EF_PIPELINE_DIAG_OVERSIZED_GRAPH,
                        "node port count is zero or above limit", node.node_id);
        }
        total_ports += node.ports.size();
        if (total_ports > EF_PIPELINE_MAX_TOTAL_PORTS) {
            return fail(result, EF_PIPELINE_DIAG_OVERSIZED_GRAPH, "total port count above limit",
                        node.node_id);
        }
        std::set<std::string> port_names;
        std::vector<Port> inputs;
        std::vector<Port> outputs;
        for (const Port& port : node.ports) {
            if (!printable(port.port_id, EF_PIPELINE_PORT_ID_MAX, false)) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "invalid port_id",
                            node.node_id);
            }
            if (!port_names.insert(port.port_id).second) {
                return fail(result, EF_PIPELINE_DIAG_DUPLICATE_PORT, "duplicate port_id in node",
                            node.node_id);
            }
            if (dtype_size(port.spec.dtype) == 0 || port.spec.rank == 0 ||
                port.spec.rank > EF_MAX_TENSOR_RANK || port.spec.byte_count == 0) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "invalid port tensor type",
                            node.node_id);
            }
            for (uint32_t d = 0; d < port.spec.rank; ++d) {
                if (port.spec.shape[d] <= 0) {
                    return fail(result, EF_PIPELINE_DIAG_SHAPE_MISMATCH,
                                "port dimensions must be positive static dims", node.node_id);
                }
            }
            if (port.is_input) {
                input_port_index[i][port.port_id] = inputs.size();
                inputs.push_back(port);
            } else {
                output_port_index[i][port.port_id] = outputs.size();
                outputs.push_back(port);
            }
        }
        if (inputs.empty() || outputs.empty()) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "node requires at least one input and one output port", node.node_id);
        }
        if (static_cast<int>(node.aggregation_policy) < EF_PIPELINE_AGGREGATION_NONE ||
            static_cast<int>(node.aggregation_policy) > EF_PIPELINE_AGGREGATION_ALLOW_SKIPPED) {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                        "invalid aggregation policy", node.node_id);
        }
        auto same_shape = [&](const Port& a, const Port& b) {
            return spec_equal(a.spec, b.spec);
        };
        if (kind == EF_PIPELINE_NODE_MODEL) {
            if (static_cast<int>(node.aggregation_policy) != EF_PIPELINE_AGGREGATION_NONE ||
                !node.op_name.empty() || node.param_count != 0) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "model node carries op/aggregation fields", node.node_id);
            }
            if (inputs.size() != 1 || outputs.size() != 1) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "model node requires exactly one input and one output port",
                            node.node_id);
            }
            if (!printable(node.model.model_id, EF_MODEL_ID_MAX, false) ||
                node.model.version <= 0 ||
                !printable(node.model.variant, EF_MODEL_VARIANT_MAX, false) ||
                !is_hex64(node.model.manifest_digest)) {
                return fail(result, EF_PIPELINE_DIAG_MODEL_PIN_INVALID,
                            "model node pin is incomplete or malformed", node.node_id);
            }
            const ModelFact* match = nullptr;
            for (const auto& fact : context.model_facts) {
                if (fact.pin.model_id == node.model.model_id &&
                    fact.pin.version == node.model.version &&
                    fact.pin.variant == node.model.variant &&
                    fact.pin.manifest_digest == node.model.manifest_digest) {
                    if (match != nullptr) {
                        return fail(result, EF_PIPELINE_DIAG_MODEL_PIN_INVALID,
                                    "duplicate model fact for pinned identity", node.node_id);
                    }
                    match = &fact;
                }
            }
            if (match == nullptr) {
                return fail(result, EF_PIPELINE_DIAG_MODEL_PIN_INVALID,
                            "no pinned model fact matches exact model/version/variant/digest",
                            node.node_id);
            }
            if (!match->trusted) {
                return fail(result, EF_PIPELINE_DIAG_MODEL_NOT_TRUSTED,
                            "pinned model digest lacks M2 trust verdict", node.node_id);
            }
            if (!match->compatible) {
                return fail(result, EF_PIPELINE_DIAG_MODEL_INCOMPATIBLE,
                            "M3 runtime resolution is not compatible", node.node_id);
            }
            if (match->stale) {
                return fail(result, EF_PIPELINE_DIAG_MODEL_STALE,
                            "capability snapshot is stale", node.node_id);
            }
            if (!is_hex64(match->pin.capability_snapshot_key) ||
                !printable(match->pin.runtime_id, EF_RUNTIME_ID_MAX, false) ||
                !printable(match->pin.runtime_version, EF_RUNTIME_VERSION_MAX, false) ||
                !printable(match->pin.runtime_build, EF_RUNTIME_BUILD_MAX, true)) {
                return fail(result, EF_PIPELINE_DIAG_MODEL_PIN_INVALID,
                            "model fact runtime identity/snapshot key is malformed", node.node_id);
            }
            if (context.has_capabilities) {
                if (match->pin.runtime_id != context.runtime_id ||
                    match->pin.runtime_version != context.runtime_version ||
                    match->pin.runtime_build != context.runtime_build ||
                    match->pin.capability_snapshot_key != context.capability_snapshot_key) {
                    return fail(result, EF_PIPELINE_DIAG_MODEL_STALE,
                                "model fact does not match current runtime capability snapshot",
                                node.node_id);
                }
            }
            resolved_model_pins[i] = match->pin;
        } else if (kind == EF_PIPELINE_NODE_OP) {
            if (static_cast<int>(node.aggregation_policy) != EF_PIPELINE_AGGREGATION_NONE ||
                !node.model.model_id.empty() || node.model.version != 0 ||
                !node.model.variant.empty() || !node.model.manifest_digest.empty()) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "operation node carries model/aggregation fields", node.node_id);
            }
            if (node.op_name == "identity") {
                if (node.param_count != 0 || inputs.size() != 1 || outputs.size() != 1 ||
                    !same_shape(inputs[0], outputs[0])) {
                    return fail(result, EF_PIPELINE_DIAG_TYPE_MISMATCH,
                                "identity requires one matching input/output port and no params",
                                node.node_id);
                }
            } else if (node.op_name == "scale_bias") {
                if (node.param_count != 2 || !std::isfinite(node.params[0]) ||
                    !std::isfinite(node.params[1]) || inputs.size() != 1 || outputs.size() != 1 ||
                    inputs[0].spec.dtype != EF_DTYPE_FLOAT32 ||
                    outputs[0].spec.dtype != EF_DTYPE_FLOAT32 ||
                    !same_shape(inputs[0], outputs[0])) {
                    return fail(result, EF_PIPELINE_DIAG_TYPE_MISMATCH,
                                "scale_bias requires FLOAT32 matching ports and 2 finite params",
                                node.node_id);
                }
            } else {
                return fail(result, EF_PIPELINE_DIAG_UNSUPPORTED_OPERATION,
                            "operation is not in the M6 allowlist", node.node_id);
            }
        } else { // AGGREGATE
            if (node.op_name != "sum" || node.param_count != 0 ||
                !node.model.model_id.empty() || node.model.version != 0 ||
                !node.model.variant.empty() || !node.model.manifest_digest.empty()) {
                return fail(result, EF_PIPELINE_DIAG_UNSUPPORTED_OPERATION,
                            "aggregate node supports only allowlisted sum op", node.node_id);
            }
            if (static_cast<int>(node.aggregation_policy) != EF_PIPELINE_AGGREGATION_REQUIRE_ALL &&
                static_cast<int>(node.aggregation_policy) != EF_PIPELINE_AGGREGATION_ALLOW_SKIPPED) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR,
                            "aggregate node requires explicit aggregation policy", node.node_id);
            }
            if (inputs.empty() || inputs.size() > EF_PIPELINE_MAX_PORTS_PER_NODE ||
                outputs.size() != 1 || outputs[0].spec.dtype != EF_DTYPE_FLOAT32) {
                return fail(result, EF_PIPELINE_DIAG_TYPE_MISMATCH,
                            "aggregate requires 1..8 FLOAT32 inputs and one FLOAT32 output",
                            node.node_id);
            }
            for (const auto& input : inputs) {
                if (input.spec.dtype != EF_DTYPE_FLOAT32 || !same_shape(input, outputs[0])) {
                    return fail(result, EF_PIPELINE_DIAG_SHAPE_MISMATCH,
                                "aggregate inputs must match output FLOAT32 shape", node.node_id);
                }
            }
        }
        if (node.resource_estimate_bytes >
            std::numeric_limits<uint64_t>::max() - total_resource) {
            return fail(result, EF_PIPELINE_DIAG_RESOURCE_OVER_BOUND,
                        "resource estimate overflow", node.node_id);
        }
        total_resource += node.resource_estimate_bytes;
        if (total_resource > context.resource_limit_bytes) {
            return fail(result, EF_PIPELINE_DIAG_RESOURCE_OVER_BOUND,
                        "sum of node resource estimates exceeds compile limit", node.node_id);
        }
    }

    // 3. Edges: references, duplicate detection, exact port typing, conditions.
    std::set<std::tuple<int, int, uint32_t, std::string, uint32_t, std::string>> edge_tuples;
    std::vector<std::vector<bool>> input_data_used(descriptor.nodes.size());
    std::vector<std::map<int, int>> condition_count(descriptor.nodes.size());
    for (size_t i = 0; i < descriptor.nodes.size(); ++i) {
        input_data_used[i].assign(input_port_index[i].size(), false);
    }
    std::vector<PlanEdge> plan_edges;
    plan_edges.reserve(descriptor.edges.size());
    std::vector<std::vector<size_t>> adjacency(descriptor.nodes.size());
    std::vector<int> indegree(descriptor.nodes.size(), 0);
    for (size_t ei = 0; ei < descriptor.edges.size(); ++ei) {
        const Edge& edge = descriptor.edges[ei];
        auto from_it = desc_index_by_id.find(edge.from_node);
        auto to_it = desc_index_by_id.find(edge.to_node);
        if (from_it == desc_index_by_id.end() || to_it == desc_index_by_id.end()) {
            return fail(result, EF_PIPELINE_DIAG_MISSING_REFERENCE,
                        "edge references missing node", edge.from_node);
        }
        const size_t from_index = from_it->second;
        const size_t to_index = to_it->second;
        auto source_port = output_port_index[from_index].find(edge.from_port);
        if (source_port == output_port_index[from_index].end()) {
            return fail(result, EF_PIPELINE_DIAG_MISSING_REFERENCE,
                        "edge source output port does not exist", edge.from_node);
        }
        const auto tuple_key = std::make_tuple(
            static_cast<int>(edge.kind), static_cast<int>(edge.condition), edge.from_node,
            edge.from_port, edge.to_node, edge.to_port);
        if (!edge_tuples.insert(tuple_key).second) {
            return fail(result, EF_PIPELINE_DIAG_DUPLICATE_EDGE, "duplicate edge", edge.from_node);
        }
        if (static_cast<int>(edge.kind) == EF_PIPELINE_EDGE_DATA) {
            if (static_cast<int>(edge.condition) != EF_PIPELINE_CONDITION_ALWAYS) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_CONDITION,
                            "data edge must use ALWAYS condition", edge.to_node);
            }
            auto dest_port = input_port_index[to_index].find(edge.to_port);
            if (dest_port == input_port_index[to_index].end()) {
                return fail(result, EF_PIPELINE_DIAG_MISSING_REFERENCE,
                            "edge destination input port does not exist", edge.to_node);
            }
            if (input_data_used[to_index][dest_port->second]) {
                return fail(result, EF_PIPELINE_DIAG_DUPLICATE_EDGE,
                            "input port already has a data edge", edge.to_node);
            }
            input_data_used[to_index][dest_port->second] = true;
            const Port& src = descriptor.nodes[from_index].ports[0]; // placeholder
            (void)src;
            // Resolve source/destination port specs from the split index maps.
            // Find actual ports via node.ports lists.
            const Port* source_spec = nullptr;
            const Port* dest_spec = nullptr;
            size_t out_seen = 0;
            size_t in_seen = 0;
            for (const Port& p : descriptor.nodes[from_index].ports) {
                if (p.is_input) continue;
                if (out_seen++ == source_port->second) {
                    source_spec = &p;
                    break;
                }
            }
            for (const Port& p : descriptor.nodes[to_index].ports) {
                if (!p.is_input) continue;
                if (in_seen++ == dest_port->second) {
                    dest_spec = &p;
                    break;
                }
            }
            if (source_spec == nullptr || dest_spec == nullptr) {
                return fail(result, EF_PIPELINE_DIAG_INTERNAL, "port resolution failed",
                            edge.to_node);
            }
            if (source_spec->spec.dtype != dest_spec->spec.dtype) {
                return fail(result, EF_PIPELINE_DIAG_TYPE_MISMATCH,
                            "edge connects incompatible dtypes; no implicit conversion",
                            edge.to_node);
            }
            if (source_spec->spec.rank != dest_spec->spec.rank ||
                source_spec->spec.byte_count != dest_spec->spec.byte_count) {
                return fail(result, EF_PIPELINE_DIAG_SHAPE_MISMATCH,
                            "edge connects incompatible tensor shapes", edge.to_node);
            }
            for (uint32_t d = 0; d < source_spec->spec.rank; ++d) {
                if (source_spec->spec.shape[d] != dest_spec->spec.shape[d]) {
                    return fail(result, EF_PIPELINE_DIAG_SHAPE_MISMATCH,
                                "edge connects incompatible tensor shapes", edge.to_node);
                }
            }
            PlanEdge pe;
            pe.kind = EdgeKind::Data;
            pe.condition = Condition::Always;
            pe.from_node = edge.from_node;
            pe.to_node = edge.to_node;
            pe.from_node_index = from_index;
            pe.to_node_index = to_index;
            pe.from_port_index = source_port->second;
            pe.to_port_index = static_cast<int>(dest_port->second);
            pe.edge_index = plan_edges.size();
            plan_edges.push_back(pe);
            adjacency[from_index].push_back(plan_edges.size()); // adjust later? only count
            (void)adjacency;
            indegree[to_index]++;
        } else if (static_cast<int>(edge.kind) == EF_PIPELINE_EDGE_CONDITION) {
            if (!edge.to_port.empty()) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_CONDITION,
                            "condition edge must not target a data port", edge.to_node);
            }
            if (static_cast<int>(edge.condition) != EF_PIPELINE_CONDITION_TRUE &&
                static_cast<int>(edge.condition) != EF_PIPELINE_CONDITION_FALSE) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_CONDITION,
                            "condition edge must be TRUE or FALSE", edge.to_node);
            }
            const Port* source_spec = nullptr;
            size_t out_seen = 0;
            for (const Port& p : descriptor.nodes[from_index].ports) {
                if (p.is_input) continue;
                if (out_seen++ == source_port->second) {
                    source_spec = &p;
                    break;
                }
            }
            if (source_spec == nullptr || source_spec->spec.dtype != EF_DTYPE_INT32 ||
                source_spec->spec.rank != 1 || source_spec->spec.shape[0] != 1) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_CONDITION,
                            "condition source must be INT32 rank-1 shape [1] boolean metadata",
                            edge.from_node);
            }
            if (condition_count[to_index][static_cast<int>(edge.condition)] != 0) {
                return fail(result, EF_PIPELINE_DIAG_INVALID_CONDITION,
                            "duplicate condition edge for target node", edge.to_node);
            }
            condition_count[to_index][static_cast<int>(edge.condition)] = 1;
            PlanEdge pe;
            pe.kind = EdgeKind::Condition;
            pe.condition = edge.condition;
            pe.from_node = edge.from_node;
            pe.to_node = edge.to_node;
            pe.from_node_index = from_index;
            pe.to_node_index = to_index;
            pe.from_port_index = source_port->second;
            pe.to_port_index = -1;
            pe.edge_index = plan_edges.size();
            plan_edges.push_back(pe);
            indegree[to_index]++;
        } else {
            return fail(result, EF_PIPELINE_DIAG_INVALID_DESCRIPTOR, "unsupported edge kind",
                        edge.to_node);
        }
    }

    // Sort edges deterministically by semantic tuple; rebuild edge_index.
    std::sort(plan_edges.begin(), plan_edges.end(), [](const PlanEdge& a, const PlanEdge& b) {
        return std::tie(a.kind, a.condition, a.from_node, a.from_port_index, a.to_node,
                        a.to_port_index) <
               std::tie(b.kind, b.condition, b.from_node, b.from_port_index, b.to_node,
                        b.to_port_index);
    });
    for (size_t i = 0; i < plan_edges.size(); ++i) plan_edges[i].edge_index = i;

    // 4. Deterministic topological order + cycle witness.
    std::vector<std::vector<size_t>> outgoing_nodes(descriptor.nodes.size());
    for (const auto& edge : plan_edges) {
        outgoing_nodes[edge.from_node_index].push_back(edge.to_node_index);
    }
    for (auto& list : outgoing_nodes) {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
    }
    std::vector<int> in_deg(descriptor.nodes.size(), 0);
    for (const auto& edge : plan_edges) in_deg[edge.to_node_index]++;
    using MinHeapItem = std::pair<uint32_t, size_t>;
    std::priority_queue<MinHeapItem, std::vector<MinHeapItem>, std::greater<MinHeapItem>> ready;
    for (size_t i = 0; i < descriptor.nodes.size(); ++i) {
        if (in_deg[i] == 0) ready.emplace(descriptor.nodes[i].node_id, i);
    }
    std::vector<size_t> topo;
    while (!ready.empty()) {
        const auto [id, index] = ready.top();
        ready.pop();
        (void)id;
        topo.push_back(index);
        for (size_t next : outgoing_nodes[index]) {
            if (--in_deg[next] == 0) {
                ready.emplace(descriptor.nodes[next].node_id, next);
            }
        }
    }
    if (topo.size() != descriptor.nodes.size()) {
        // Build a concrete cycle witness via DFS on the residual graph.
        std::vector<int> color(descriptor.nodes.size(), 0);
        std::vector<size_t> stack;
        std::string witness;
        std::function<bool(size_t)> dfs = [&](size_t u) -> bool {
            color[u] = 1;
            stack.push_back(u);
            for (size_t v : outgoing_nodes[u]) {
                if (color[v] == 0) {
                    if (dfs(v)) return true;
                } else if (color[v] == 1) {
                    auto it = std::find(stack.begin(), stack.end(), v);
                    std::ostringstream out;
                    for (auto start = it; start != stack.end(); ++start) {
                        out << descriptor.nodes[*start].node_id << "->";
                    }
                    out << descriptor.nodes[v].node_id;
                    witness = out.str();
                    return true;
                }
            }
            stack.pop_back();
            color[u] = 2;
            return false;
        };
        for (size_t i = 0; i < descriptor.nodes.size() && witness.empty(); ++i) {
            if (color[i] == 0) dfs(i);
        }
        return fail(result, EF_PIPELINE_DIAG_CYCLE, "graph contains a cycle",
                    witness.empty() ? 0 : descriptor.nodes[topo.empty() ? 0 : 0].node_id, witness);
    }
    // Depth check over deterministic topo order.
    std::vector<uint32_t> depth(descriptor.nodes.size(), 1);
    uint32_t max_depth = 1;
    for (size_t idx : topo) {
        for (size_t next : outgoing_nodes[idx]) {
            depth[next] = std::max(depth[next], depth[idx] + 1);
            max_depth = std::max(max_depth, depth[next]);
        }
    }
    if (max_depth > EF_PIPELINE_MAX_NODES) {
        return fail(result, EF_PIPELINE_DIAG_OVERSIZED_GRAPH, "graph depth above limit");
    }

    // 5. Build immutable plan in deterministic topo order.
    auto plan = std::make_shared<CompiledPlan>();
    plan->descriptor = descriptor;
    plan->total_resource_estimate = total_resource;
    std::vector<size_t> topo_position(descriptor.nodes.size(), 0);
    for (size_t pos = 0; pos < topo.size(); ++pos) {
        topo_position[topo[pos]] = pos;
    }
    plan->nodes.resize(topo.size());
    for (size_t pos = 0; pos < topo.size(); ++pos) {
        const size_t desc_idx = topo[pos];
        const Node& node = descriptor.nodes[desc_idx];
        PlanNode pn;
        pn.node_id = node.node_id;
        pn.kind = node.kind;
        pn.effective_failure_policy =
            node.failure_policy == FailurePolicy::Inherit
                ? descriptor.failure_policy
                : node.failure_policy;
        pn.aggregation_policy = node.aggregation_policy;
        pn.task_class = node.task_class;
        pn.priority = node.priority;
        pn.deadline_offset_ns = node.deadline_offset_ns;
        pn.resource_estimate_bytes = node.resource_estimate_bytes;
        pn.model = resolved_model_pins[desc_idx];
        pn.op_name = node.op_name;
        pn.param_count = node.param_count;
        for (uint32_t p = 0; p < EF_PIPELINE_MAX_PARAMS; ++p) pn.params[p] = node.params[p];
        for (const Port& port : node.ports) {
            if (port.is_input) pn.inputs.push_back(port);
            else pn.outputs.push_back(port);
        }
        pn.graph_inputs.reserve(pn.inputs.size());
        for (size_t port_index = 0; port_index < pn.inputs.size(); ++port_index) {
            if (!input_data_used[desc_idx][port_index]) {
                pn.graph_inputs.push_back(port_index);
            }
        }
        plan->node_index_by_id[node.node_id] = pos;
        plan->nodes[pos] = std::move(pn);
    }
    plan->edges.resize(plan_edges.size());
    for (const auto& pe : plan_edges) {
        PlanEdge mapped = pe;
        mapped.from_node_index = topo_position[pe.from_node_index];
        mapped.to_node_index = topo_position[pe.to_node_index];
        mapped.from_node = plan->nodes[mapped.from_node_index].node_id;
        mapped.to_node = plan->nodes[mapped.to_node_index].node_id;
        mapped.edge_index = &pe - plan_edges.data();
        plan->edges[mapped.edge_index] = mapped;
        PlanNode& from = plan->nodes[mapped.from_node_index];
        PlanNode& to = plan->nodes[mapped.to_node_index];
        if (mapped.kind == EdgeKind::Data) {
            from.outgoing_data.push_back(mapped.edge_index);
            to.incoming_data.push_back(mapped.edge_index);
        } else {
            from.outgoing_condition.push_back(mapped.edge_index);
            to.incoming_condition.push_back(mapped.edge_index);
        }
    }

    // 6. Outputs.
    std::set<std::pair<uint32_t, std::string>> seen_outputs;
    for (const auto& out : descriptor.outputs) {
        auto node_it = desc_index_by_id.find(out.node_id);
        if (node_it == desc_index_by_id.end()) {
            return fail(result, EF_PIPELINE_DIAG_OUTPUT_INVALID,
                        "graph output references missing node", out.node_id);
        }
        auto port_it = output_port_index[node_it->second].find(out.port_id);
        if (port_it == output_port_index[node_it->second].end()) {
            return fail(result, EF_PIPELINE_DIAG_OUTPUT_INVALID,
                        "graph output references missing output port", out.node_id);
        }
        if (!seen_outputs.insert({out.node_id, out.port_id}).second) {
            return fail(result, EF_PIPELINE_DIAG_OUTPUT_INVALID,
                        "duplicate graph output reference", out.node_id);
        }
        PlanOutput po;
        po.node_id = out.node_id;
        po.node_index = topo_position[node_it->second];
        po.port_index = port_it->second;
        po.port_id = out.port_id;
        plan->outputs.push_back(std::move(po));
    }

    // 7. Reachability check over DAG (must be from a root).
    {
        std::vector<bool> visited(descriptor.nodes.size(), false);
        std::queue<size_t> q;
        for (size_t i = 0; i < descriptor.nodes.size(); ++i) {
            if (plan->nodes[topo_position[i]].incoming_data.empty() &&
                plan->nodes[topo_position[i]].incoming_condition.empty()) {
                q.push(i);
                visited[i] = true;
            }
        }
        while (!q.empty()) {
            const size_t u = q.front();
            q.pop();
            for (size_t v : outgoing_nodes[u]) {
                if (!visited[v]) {
                    visited[v] = true;
                    q.push(v);
                }
            }
        }
        for (size_t i = 0; i < descriptor.nodes.size(); ++i) {
            if (!visited[i]) {
                return fail(result, EF_PIPELINE_DIAG_UNREACHABLE_NODE,
                            "node is not reachable from any root", descriptor.nodes[i].node_id);
            }
        }
    }

    plan->canonical_text = plan_canonical_text(*plan);
    model::Sha256 hash;
    hash.update(plan->canonical_text.data(), plan->canonical_text.size());
    plan->digest = hash.hex_digest();
    result.plan = plan;
    return result;
}

}  // namespace edgeflow::pipeline
