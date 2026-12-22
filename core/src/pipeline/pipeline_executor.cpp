#include "pipeline/pipeline_internal.h"

#include "model/sha256.h"
#include "telemetry/telemetry_internal.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <set>
#include <sstream>
#include <thread>

namespace edgeflow::pipeline {
namespace {

uint64_t steady_now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

uint64_t saturating_add(uint64_t a, uint64_t b) {
    if (a > std::numeric_limits<uint64_t>::max() - b) return std::numeric_limits<uint64_t>::max();
    return a + b;
}

std::string buffer_digest(const std::shared_ptr<Buffer>& buffer) {
    if (!buffer) return "";
    model::Sha256 hash;
    hash.update(buffer->data(), buffer->size());
    return hash.hex_digest();
}

std::string join_reason(const std::string& base, const std::string& extra) {
    if (base.empty()) return extra;
    if (extra.empty()) return base;
    return base + ": " + extra;
}

ef_telemetry_reason_code_t telemetry_reason_from_string(const std::string& reason) {
    if (reason.empty() || reason == "completed" || reason == "tolerated_failure" ||
        reason == "outputs_skipped") {
        return EF_TELEMETRY_REASON_NONE;
    }
    if (reason.find("deadline") != std::string::npos) return EF_TELEMETRY_REASON_DEADLINE_EXPIRED;
    if (reason.find("queue") != std::string::npos) return EF_TELEMETRY_REASON_QUEUE_FULL;
    if (reason.find("budget") != std::string::npos) return EF_TELEMETRY_REASON_BUDGET_EXHAUSTED;
    if (reason.find("condition") != std::string::npos) return EF_TELEMETRY_REASON_CONDITION_SKIPPED;
    if (reason.find("upstream") != std::string::npos) return EF_TELEMETRY_REASON_UPSTREAM_FAILED;
    if (reason.find("skipped") != std::string::npos) return EF_TELEMETRY_REASON_ALL_INPUTS_SKIPPED;
    if (reason.find("fail_fast") != std::string::npos) return EF_TELEMETRY_REASON_FAIL_FAST;
    if (reason.find("predicate") != std::string::npos) return EF_TELEMETRY_REASON_PREDICATE_ERROR;
    if (reason.find("cancel") != std::string::npos) return EF_TELEMETRY_REASON_CANCELLED;
    if (reason.find("scheduler_rejected") != std::string::npos) return EF_TELEMETRY_REASON_ADMISSION_REJECTED;
    return EF_TELEMETRY_REASON_INTERNAL_ERROR;
}

ef_telemetry_event_code_t telemetry_run_status_code(ef_pipeline_run_status_t status) {
    return status == EF_PIPELINE_RUN_COMPLETED || status == EF_PIPELINE_RUN_PARTIAL_SUCCESS ||
                   status == EF_PIPELINE_RUN_SKIPPED
               ? EF_TELEMETRY_EVENT_RUN_END
               : EF_TELEMETRY_EVENT_RUN_END;
}

enum class NodeState { Pending, Running, Succeeded, Failed, Cancelled, Skipped };

struct NodeRuntime {
    NodeState state = NodeState::Pending;
    ef_status_t result_status = EF_OK;
    std::string reason;
    uint64_t handle = 0;
    uint64_t generation = 0;
    uint32_t submit_order = 0;
    uint32_t completion_order = 0;
    uint64_t queue_wait_ns = 0;
    uint64_t service_ns = 0;
    bool submit_requested = false;
    uint64_t telemetry_span_id = 0;
};

}  // namespace

M5PipelineScheduler::M5PipelineScheduler(std::shared_ptr<scheduler::Scheduler> scheduler)
    : scheduler_(std::move(scheduler)) {}

uint64_t M5PipelineScheduler::scheduler_id() const {
    return reinterpret_cast<uint64_t>(scheduler_.get());
}

SchedulerSubmitResult M5PipelineScheduler::submit(
    const SchedulerTaskSpec& spec, NodeWork work) {
    SchedulerSubmitResult result;
    if (!scheduler_) {
        result.status = EF_INVALID_HANDLE;
        result.error = "M5 scheduler unavailable";
        return result;
    }
    scheduler::TaskInput input;
    input.request_id = spec.request_id;
    input.task_class = static_cast<scheduler::TaskClass>(spec.task_class);
    input.priority = spec.priority;
    input.deadline_offset_ns = spec.deadline_offset_ns;
    input.service_estimate_ns = 0; // never manufacture a service estimate
    input.estimate_confidence = 0;
    input.resource_bytes = spec.resource_bytes;
    // Best-effort unknown estimate per M5-A01 policy; strict rejection of
    // unknown facts is preserved at admission (QUEUE + ESTIMATE_UNKNOWN) and
    // M6 enforces the run deadline/cancellation explicitly.
    input.mode = scheduler::PolicyMode::BestEffort;
    input.telemetry_run_id = spec.telemetry_run_id;
    input.telemetry_trace_id = spec.telemetry_trace_id;
    input.telemetry_parent_span_id = spec.telemetry_parent_span_id;
    input.telemetry_node_id = spec.telemetry_node_id;
    scheduler::TaskExecutor executor = [work = std::move(work)](
                                          const scheduler::Task&,
                                          std::shared_ptr<Buffer>* out,
                                          std::string* error) -> ef_status_t {
        NodeWorkResult node_result = work();
        if (node_result.status == EF_OK) {
            if (out) *out = std::move(node_result.output);
        } else if (error) {
            *error = node_result.error;
        }
        return node_result.status;
    };
    std::shared_ptr<scheduler::Task> task;
    ef_scheduler_decision_t decision;
    std::string error;
    result.status = scheduler_->submit(
        input, std::move(executor), spec.cancel_supported, &task, &decision, &error);
    result.outcome = decision.outcome;
    result.reason = decision.reason;
    result.detail = decision.detail;
    result.error = error;
    if (result.status != EF_OK) return result;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t handle = next_handle_++;
    active_.emplace(handle, ActiveTask{std::move(task), {}});
    result.handle = handle;
    return result;
}

void M5PipelineScheduler::cancel(uint64_t handle) {
    std::shared_ptr<scheduler::Task> task;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = active_.find(handle);
        if (it != active_.end()) task = it->second.task;
    }
    if (!task || !scheduler_) return;
    std::string error;
    scheduler_->cancel_task(task, &error);
}

void M5PipelineScheduler::release(uint64_t handle) {
    std::lock_guard<std::mutex> lock(mutex_);
    active_.erase(handle);
}

std::vector<SchedulerTaskCompletion> M5PipelineScheduler::wait_completions(uint64_t timeout_ns) {
    std::vector<SchedulerTaskCompletion> completed;
    const uint64_t start = steady_now_ns();
    const uint64_t deadline = timeout_ns == 0 ? start : saturating_add(start, timeout_ns);
    for (;;) {
        std::vector<std::pair<uint64_t, std::shared_ptr<scheduler::Task>>> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot.reserve(active_.size());
            for (const auto& entry : active_) {
                snapshot.emplace_back(entry.first, entry.second.task);
            }
        }
        std::vector<uint64_t> finished;
        for (const auto& entry : snapshot) {
            ef_scheduler_task_status_t status;
            std::memset(&status, 0, sizeof status);
            status.struct_size = sizeof status;
            status.struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
            std::string error;
            const ef_status_t poll = scheduler_->task_status(entry.second, &status, &error);
            if (poll != EF_OK) continue;
            const bool terminal = status.state == EF_TASK_STATE_COMPLETED ||
                                  status.state == EF_TASK_STATE_FAILED ||
                                  status.state == EF_TASK_STATE_CANCELLED;
            if (!terminal) continue;
            finished.push_back(entry.first);
            SchedulerTaskCompletion completion;
            completion.handle = entry.first;
            completion.queue_wait_ns = status.queue_wait_ns;
            completion.service_ns = status.service_ns;
            completion.reason = status.reason;
            if (status.state == EF_TASK_STATE_COMPLETED) {
                completion.status = EF_OK;
                std::shared_ptr<Buffer> output;
                std::string take_error;
                if (scheduler_->take_output(entry.second, &output, &take_error) == EF_OK) {
                    completion.output = std::move(output);
                } else {
                    completion.reason = "task output unavailable (noop or already taken)";
                }
            } else if (status.state == EF_TASK_STATE_CANCELLED) {
                completion.status =
                    status.result_status == EF_TIMEOUT ? EF_TIMEOUT : EF_CANCELLED;
            } else {
                completion.status = status.result_status == EF_OK ? EF_RUNTIME_ERROR
                                                                 : status.result_status;
            }
            completed.push_back(std::move(completion));
        }
        if (!finished.empty()) {
            std::lock_guard<std::mutex> lock(mutex_);
            for (uint64_t handle : finished) active_.erase(handle);
            return completed;
        }
        const uint64_t now = steady_now_ns();
        if (timeout_ns == 0 || now >= deadline) return completed;
        const uint64_t remaining = deadline - now;
        if (!snapshot.empty() && !snapshot[0].second) return completed;
        if (!snapshot.empty()) {
            // Block briefly on one task rather than busy-spinning; all active
            // tasks are polled on the next iteration.
            ef_scheduler_task_status_t status;
            std::memset(&status, 0, sizeof status);
            status.struct_size = sizeof status;
            status.struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
            std::string error;
            const uint64_t slice =
                std::min<uint64_t>(remaining, 2'000'000ull); // <= 2 ms slices
            scheduler_->wait_task(snapshot[0].second, slice, &status, &error);
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

PipelineRun::PipelineRun(CompiledPlan plan, RunOptions options)
    : plan_(std::move(plan)), options_(std::move(options)) {}

PipelineRun::~PipelineRun() = default;

ef_status_t PipelineRun::validate(std::string* error) {
    if (!options_.scheduler) {
        if (error) *error = "run options require the global M5 scheduler";
        return EF_INVALID_ARGUMENT;
    }
    if (options_.max_inflight_nodes == 0) options_.max_inflight_nodes = 4;
    if (options_.max_inflight_nodes > EF_PIPELINE_MAX_NODES) {
        if (error) *error = "max_inflight_nodes exceeds graph limit";
        return EF_INVALID_ARGUMENT;
    }
    if (options_.max_live_intermediate_bytes == 0) {
        options_.max_live_intermediate_bytes = EF_PIPELINE_DEFAULT_MAX_LIVE_INTERMEDIATE_BYTES;
    }
    if (options_.max_live_values == 0) {
        options_.max_live_values = EF_PIPELINE_MAX_LIVE_VALUES_DEFAULT;
    }
    bool has_model = false;
    for (const auto& node : plan_.nodes) {
        if (node.kind == NodeKind::Model) has_model = true;
    }
    if (has_model && !options_.model_executor) {
        if (error) *error = "graph has model nodes but no pinned model executor";
        return EF_INVALID_ARGUMENT;
    }
    // Bind graph input values: every unconnected input port must be bound, no
    // unknown/duplicate bindings and exact tensor contract match.
    std::set<std::pair<uint32_t, uint32_t>> expected_inputs;
    for (size_t node_index = 0; node_index < plan_.nodes.size(); ++node_index) {
        const PlanNode& node = plan_.nodes[node_index];
        for (size_t port_index : node.graph_inputs) {
            expected_inputs.insert({node.node_id, static_cast<uint32_t>(port_index)});
        }
    }
    std::set<std::pair<uint32_t, uint32_t>> bound;
    for (const auto& entry : options_.inputs) {
        const uint32_t node_id = entry.first.first;
        const std::string& port_id = entry.first.second;
        const auto node_it = plan_.node_index_by_id.find(node_id);
        if (node_it == plan_.node_index_by_id.end()) {
            if (error) *error = "input binding references unknown node";
            return EF_INVALID_ARGUMENT;
        }
        const PlanNode& node = plan_.nodes[node_it->second];
        int input_index = -1;
        for (size_t i = 0; i < node.inputs.size(); ++i) {
            if (node.inputs[i].port_id == port_id) {
                input_index = static_cast<int>(i);
                break;
            }
        }
        if (input_index < 0) {
            if (error) *error = "input binding references unknown input port";
            return EF_INVALID_ARGUMENT;
        }
        const std::pair<uint32_t, uint32_t> key{node_id, static_cast<uint32_t>(input_index)};
        if (expected_inputs.find(key) == expected_inputs.end()) {
            if (error) *error = "input binding targets a connected port";
            return EF_INVALID_ARGUMENT;
        }
        if (!bound.insert(key).second) {
            if (error) *error = "duplicate input binding";
            return EF_INVALID_ARGUMENT;
        }
        const TensorSpec& spec = entry.second.first;
        const auto& buffer = entry.second.second;
        if (!buffer ||
            !tensor_specs_match(node.inputs[static_cast<size_t>(input_index)].spec, spec) ||
            buffer->size() != node.inputs[static_cast<size_t>(input_index)].spec.byte_count) {
            if (error) *error = "input binding tensor contract mismatch";
            return EF_INVALID_ARGUMENT;
        }
        input_values_.emplace(value_key(node_id, static_cast<size_t>(input_index)),
                              std::make_pair(spec, buffer));
    }
    if (bound.size() != expected_inputs.size()) {
        if (error) *error = "missing graph input binding";
        return EF_INVALID_ARGUMENT;
    }
    validated_ = true;
    return EF_OK;
}

void PipelineRun::request_cancel() { cancel_requested_.store(true); }

void PipelineRun::record_event(
    const std::string& kind,
    uint32_t node_id,
    uint32_t state,
    ef_status_t status,
    const std::string& reason,
    uint64_t scheduler_id,
    uint32_t submit_order,
    uint32_t completion_order,
    const std::string& output_digest) {
    std::lock_guard<std::mutex> lock(trace_mutex_);
    TraceEvent event;
    event.sequence = trace_sequence_++;
    event.kind = kind;
    event.node_id = node_id;
    event.state = state;
    event.result_status = status;
    event.reason = reason;
    event.scheduler_id = scheduler_id;
    event.submit_order = submit_order;
    event.completion_order = completion_order;
    event.output_digest = output_digest;
    trace_.push_back(std::move(event));
}

RunOutcome PipelineRun::execute() {
    RunOutcome outcome;
    outcome.coordinator_thread_id =
        static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
    const uint64_t scheduler_id = options_.scheduler ? options_.scheduler->scheduler_id() : 0;
    if (!validated_) {
        std::string error;
        if (validate(&error) != EF_OK) {
            outcome.run_status = EF_PIPELINE_RUN_FAILED;
            outcome.result_status = EF_INVALID_ARGUMENT;
            outcome.reason = error;
            return outcome;
        }
    }
    outcome.node_statuses.resize(plan_.nodes.size());
    for (size_t i = 0; i < plan_.nodes.size(); ++i) {
        std::memset(&outcome.node_statuses[i], 0, sizeof(outcome.node_statuses[i]));
        outcome.node_statuses[i].struct_size = sizeof(outcome.node_statuses[i]);
        outcome.node_statuses[i].struct_version = EF_PIPELINE_NODE_STATUS_VERSION;
        outcome.node_statuses[i].node_id = plan_.nodes[i].node_id;
    }
    outcome.outputs.assign(plan_.outputs.size(), nullptr);
    outcome.output_digests.assign(plan_.outputs.size(), "");

    const uint64_t start_ns = steady_now_ns();
    if (telemetry::enabled()) {
        telemetry_run_id_ = telemetry::next_object_id();
        telemetry_trace_id_ = telemetry_run_id_;
        telemetry_run_span_id_ = telemetry::next_span_id();
        telemetry::CorrelationContext run_ctx;
        run_ctx.run_id = telemetry_run_id_;
        run_ctx.trace_id = telemetry_trace_id_;
        run_ctx.parent_span_id = 0;
        auto run_start = telemetry::make_base_event(EF_TELEMETRY_EVENT_RUN_START, run_ctx);
        run_start.span_id = telemetry_run_span_id_;
        run_start.status = EF_OK;
        telemetry::record_event(run_start);
    }
    const uint64_t deadline_ns =
        options_.deadline_offset_ns == 0 ? 0 : saturating_add(start_ns, options_.deadline_offset_ns);
    uint64_t deadline = deadline_ns;
    bool deadline_triggered = false;
    bool cancel_triggered = false;
    bool fail_fast_triggered = false;

    ValueRouter router(options_.max_live_intermediate_bytes, options_.max_live_values);
    std::vector<NodeRuntime> runtime(plan_.nodes.size());
    struct ActiveEntry {
        uint64_t handle = 0;
        uint64_t generation = 0;
        uint32_t submit_order = 0;
    };
    std::unordered_map<size_t, ActiveEntry> active;
    uint64_t generation_counter = 1;
    uint32_t submit_order = 0;
    uint32_t completion_order = 0;
    uint64_t max_live_observed = 0;

    auto find_output_for_node = [&](size_t node_index, size_t port_index) {
        for (const auto& output : plan_.outputs) {
            if (output.node_index == node_index && output.port_index == port_index) return true;
        }
        return false;
    };

    auto record_node_terminal = [&](size_t node_index) {
        const PlanNode& node = plan_.nodes[node_index];
        const NodeRuntime& rt = runtime[node_index];
        uint32_t state_value = 0;
        switch (rt.state) {
            case NodeState::Succeeded: state_value = EF_PIPELINE_NODE_SUCCEEDED; break;
            case NodeState::Failed: state_value = EF_PIPELINE_NODE_FAILED; break;
            case NodeState::Cancelled: state_value = EF_PIPELINE_NODE_CANCELLED; break;
            case NodeState::Skipped: state_value = EF_PIPELINE_NODE_SKIPPED; break;
            default: state_value = 0; break;
        }
        record_event("node_terminal", node.node_id, state_value, rt.result_status, rt.reason,
                     scheduler_id, rt.submit_order, rt.completion_order, "");
        if (telemetry::enabled() && telemetry_run_id_ != 0) {
            if (runtime[node_index].telemetry_span_id == 0) {
                runtime[node_index].telemetry_span_id = telemetry::next_span_id();
            }
            telemetry::CorrelationContext ctx;
            ctx.run_id = telemetry_run_id_;
            ctx.trace_id = telemetry_trace_id_;
            ctx.parent_span_id = telemetry_run_span_id_;
            ctx.node_id = node.node_id;
            auto event = telemetry::make_base_event(EF_TELEMETRY_EVENT_NODE_END, ctx);
            event.span_id = runtime[node_index].telemetry_span_id;
            event.parent_span_id = telemetry_run_span_id_;
            event.status = rt.result_status;
            event.reason_code = telemetry_reason_from_string(rt.reason);
            event.node_state = state_value;
            event.queue_wait_ns = rt.queue_wait_ns;
            event.service_ns = rt.service_ns;
            event.duration_ns = rt.service_ns;
            event.task_class = static_cast<uint32_t>(node.task_class);
            event.priority = node.priority;
            event.resource_estimate_bytes = node.resource_estimate_bytes;
            if (node.resource_estimate_bytes > 0) {
                event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
            }
            event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
            if (node.kind == NodeKind::Model) {
                telemetry::copy_token(event.model_digest, sizeof event.model_digest,
                                      node.model.manifest_digest);
                telemetry::copy_token(event.runtime_id, sizeof event.runtime_id,
                                      node.model.runtime_id);
                telemetry::copy_token(event.runtime_build, sizeof event.runtime_build,
                                      node.model.runtime_build);
            }
            if (!node.outputs.empty()) {
                event.output_dtype = node.outputs[0].spec.dtype;
                event.output_rank = node.outputs[0].spec.rank;
                for (uint32_t d = 0; d < node.outputs[0].spec.rank && d < EF_MAX_TENSOR_RANK;
                     ++d) {
                    if (node.outputs[0].spec.shape[d] > 0) {
                        event.output_dims[d] =
                            static_cast<uint64_t>(node.outputs[0].spec.shape[d]);
                    }
                }
            }
            telemetry::record_event(event);
        }
    };

    // Declared before lambdas that capture it by reference.
    std::function<void(size_t)> release_node_inputs;
    release_node_inputs = [&](size_t node_index) {
        const PlanNode& node = plan_.nodes[node_index];
        for (size_t edge_index : node.incoming_data) {
            const PlanEdge& edge = plan_.edges[edge_index];
            if (runtime[edge.from_node_index].state != NodeState::Succeeded) continue;
            const uint64_t key = value_key(edge.from_node, edge.from_port_index);
            if (!router.value_available(key)) continue;
            std::string release_error;
            router.release_consumer(key, &release_error);
        }
        for (size_t edge_index : node.incoming_condition) {
            const PlanEdge& edge = plan_.edges[edge_index];
            if (runtime[edge.from_node_index].state != NodeState::Succeeded) continue;
            const uint64_t key = value_key(edge.from_node, edge.from_port_index);
            if (!router.value_available(key)) continue;
            std::string release_error;
            router.release_consumer(key, &release_error);
        }
    };

    std::function<void(const std::string&, uint32_t, ef_status_t)> cancel_active_tasks;
    cancel_active_tasks = [&](const std::string& reason, uint32_t state_after_cancel,
                              ef_status_t status_after_cancel) {
        (void)state_after_cancel;
        (void)status_after_cancel;
        for (const auto& entry : active) {
            options_.scheduler->cancel(entry.second.handle);
        }
        record_event("cancel_active", 0, 0, EF_OK, reason, scheduler_id, 0, 0, "");
    };

    std::function<void(size_t, NodeState, ef_status_t, const std::string&)> mark_terminal;
    mark_terminal = [&](size_t node_index, NodeState state, ef_status_t status,
                        const std::string& reason) {
        NodeRuntime& rt = runtime[node_index];
        if (rt.state != NodeState::Pending && rt.state != NodeState::Running) return;
        rt.state = state;
        rt.result_status = status;
        rt.reason = reason;
        if (rt.state == NodeState::Failed && !fail_fast_triggered) {
            const PlanNode& node = plan_.nodes[node_index];
            if (node.effective_failure_policy == FailurePolicy::FailFast) {
                fail_fast_triggered = true;
                cancel_active_tasks("node_failure_fail_fast", 0, EF_OK);
                for (size_t i = 0; i < plan_.nodes.size(); ++i) {
                    if (runtime[i].state == NodeState::Pending) {
                        runtime[i].state = NodeState::Skipped;
                        runtime[i].result_status = EF_CANCELLED;
                        runtime[i].reason = "fail_fast";
                        release_node_inputs(i);
                        record_node_terminal(i);
                    }
                }
            }
        }
        release_node_inputs(node_index);
        record_node_terminal(node_index);
    };

    // Deterministic dependency/branch propagation: marks skipped/failed nodes
    // whose upstream terminal states/conditions decide them, returns ready nodes
    // in deterministic node_id order.
    auto propagate = [&]() {
        std::vector<size_t> ready;
        bool changed = true;
        while (changed) {
            changed = false;
            for (size_t node_index = 0; node_index < plan_.nodes.size(); ++node_index) {
                NodeRuntime& rt = runtime[node_index];
                if (rt.state != NodeState::Pending) continue;
                const PlanNode& node = plan_.nodes[node_index];
                bool all_upstream_terminal = true;
                for (size_t edge_index : node.incoming_data) {
                    const PlanEdge& edge = plan_.edges[edge_index];
                    const NodeState upstream = runtime[edge.from_node_index].state;
                    if (upstream == NodeState::Pending || upstream == NodeState::Running) {
                        all_upstream_terminal = false;
                        break;
                    }
                }
                if (all_upstream_terminal) {
                    for (size_t edge_index : node.incoming_condition) {
                        const PlanEdge& edge = plan_.edges[edge_index];
                        const NodeState upstream = runtime[edge.from_node_index].state;
                        if (upstream == NodeState::Pending || upstream == NodeState::Running) {
                            all_upstream_terminal = false;
                            break;
                        }
                    }
                }
                if (!all_upstream_terminal) continue;

                bool skip = false;
                bool failed = false;
                ef_status_t fail_status = EF_OK;
                std::string skip_reason;
                std::string fail_reason;
                // Conditions first (branch selection).
                for (size_t edge_index : node.incoming_condition) {
                    const PlanEdge& edge = plan_.edges[edge_index];
                    const NodeRuntime& upstream = runtime[edge.from_node_index];
                    if (upstream.state == NodeState::Failed) {
                        skip = true;
                        skip_reason = "upstream_failed";
                        break;
                    }
                    if (upstream.state == NodeState::Cancelled) {
                        skip = true;
                        skip_reason = "upstream_cancelled";
                        break;
                    }
                    if (upstream.state == NodeState::Skipped) {
                        skip = true;
                        skip_reason = "upstream_skipped";
                        break;
                    }
                    const uint64_t key = value_key(edge.from_node, edge.from_port_index);
                    auto value = router.acquire(key);
                    if (!value || value->buffer->size() < sizeof(int32_t)) {
                        failed = true;
                        fail_status = EF_RUNTIME_ERROR;
                        fail_reason = "predicate_input_missing";
                        break;
                    }
                    int32_t predicate = 0;
                    std::memcpy(&predicate, value->buffer->data(), sizeof(predicate));
                    if (predicate != 0 && predicate != 1) {
                        failed = true;
                        fail_status = EF_INVALID_ARGUMENT;
                        fail_reason = "predicate_type_error";
                        break;
                    }
                    const bool want_true = edge.condition == Condition::True;
                    const bool selected = want_true ? (predicate == 1) : (predicate == 0);
                    if (!selected) {
                        skip = true;
                        skip_reason = "condition_not_selected";
                        break;
                    }
                }
                if (!skip && !failed) {
                    bool any_present = false;
                    std::string data_skip_reason;
                    for (size_t edge_index : node.incoming_data) {
                        const PlanEdge& edge = plan_.edges[edge_index];
                        const NodeRuntime& upstream = runtime[edge.from_node_index];
                        if (upstream.state == NodeState::Failed) {
                            skip = true;
                            data_skip_reason = "upstream_failed";
                            break;
                        }
                        if (upstream.state == NodeState::Cancelled) {
                            skip = true;
                            data_skip_reason = "upstream_cancelled";
                            break;
                        }
                        if (upstream.state == NodeState::Skipped) {
                            if (node.kind == NodeKind::Aggregate &&
                                node.aggregation_policy == AggregationPolicy::AllowSkipped) {
                                continue;
                            }
                            skip = true;
                            data_skip_reason = "upstream_skipped";
                            break;
                        }
                        const uint64_t key = value_key(edge.from_node, edge.from_port_index);
                        if (!router.value_available(key)) {
                            failed = true;
                            fail_status = EF_INTERNAL_ERROR;
                            fail_reason = "dependency_value_missing";
                            break;
                        }
                        any_present = true;
                    }
                    if (!skip && !failed && node.kind == NodeKind::Aggregate &&
                        node.aggregation_policy == AggregationPolicy::AllowSkipped &&
                        !any_present && !node.incoming_data.empty()) {
                        skip = true;
                        data_skip_reason = "all_inputs_skipped";
                    }
                    if (skip) skip_reason = data_skip_reason;
                }
                if (failed) {
                    mark_terminal(node_index, NodeState::Failed, fail_status, fail_reason);
                    changed = true;
                } else if (skip) {
                    mark_terminal(node_index, NodeState::Skipped, EF_OK, skip_reason);
                    changed = true;
                }
            }
        }
        for (size_t node_index = 0; node_index < plan_.nodes.size(); ++node_index) {
            if (runtime[node_index].state != NodeState::Pending) continue;
            const PlanNode& node = plan_.nodes[node_index];
            bool all_upstream_terminal = true;
            for (size_t edge_index : node.incoming_data) {
                const NodeState up = runtime[plan_.edges[edge_index].from_node_index].state;
                if (up == NodeState::Pending || up == NodeState::Running) {
                    all_upstream_terminal = false;
                    break;
                }
            }
            if (all_upstream_terminal) {
                for (size_t edge_index : node.incoming_condition) {
                    const NodeState up = runtime[plan_.edges[edge_index].from_node_index].state;
                    if (up == NodeState::Pending || up == NodeState::Running) {
                        all_upstream_terminal = false;
                        break;
                    }
                }
            }
            if (all_upstream_terminal) ready.push_back(node_index);
        }
        std::sort(ready.begin(), ready.end(), [&](size_t a, size_t b) {
            return plan_.nodes[a].node_id < plan_.nodes[b].node_id;
        });
        return ready;
    };

    // Coordinator loop on the caller thread. All node work runs on the
    // injected scheduler (production M5 workers); no graph threads are created.
    for (;;) {
        const uint64_t now = steady_now_ns();
        if (cancel_requested_.load() && !cancel_triggered) {
            cancel_triggered = true;
            cancel_active_tasks("run_cancelled", 0, EF_CANCELLED);
            for (size_t i = 0; i < plan_.nodes.size(); ++i) {
                if (runtime[i].state == NodeState::Pending) {
                    mark_terminal(i, NodeState::Cancelled, EF_CANCELLED, "run_cancelled");
                }
            }
        } else if (deadline != 0 && now >= deadline && !deadline_triggered && !cancel_triggered) {
            deadline_triggered = true;
            cancel_active_tasks("run_deadline_exceeded", 0, EF_TIMEOUT);
            for (size_t i = 0; i < plan_.nodes.size(); ++i) {
                if (runtime[i].state == NodeState::Pending) {
                    mark_terminal(i, NodeState::Skipped, EF_TIMEOUT, "run_deadline_exceeded");
                }
            }
        }
        if (!cancel_triggered && !deadline_triggered && !fail_fast_triggered) {
            const std::vector<size_t> ready = propagate();
            for (size_t node_index : ready) {
                if (active.size() >= options_.max_inflight_nodes) break;
                NodeRuntime& rt = runtime[node_index];
                if (rt.state != NodeState::Pending) continue;
                const PlanNode& node = plan_.nodes[node_index];
                uint64_t node_deadline_offset = 0;
                if (node.deadline_offset_ns > 0 || deadline != 0) {
                    uint64_t remaining = node.deadline_offset_ns;
                    if (deadline != 0) {
                        const uint64_t now2 = steady_now_ns();
                        if (now2 >= deadline) {
                            deadline_triggered = true;
                            cancel_active_tasks("run_deadline_exceeded", 0, EF_TIMEOUT);
                            break;
                        }
                        const uint64_t run_remaining = deadline - now2;
                        remaining = remaining == 0 ? run_remaining : std::min(remaining, run_remaining);
                    }
                    node_deadline_offset = remaining;
                }
                SchedulerTaskSpec spec;
                spec.request_id = plan_.descriptor.pipeline_id + ":n" + std::to_string(node.node_id);
                spec.task_class = node.task_class;
                spec.priority = node.priority;
                spec.deadline_offset_ns = node_deadline_offset;
                spec.resource_bytes = node.resource_estimate_bytes;
                spec.cancel_supported = false;
                if (telemetry::enabled() && telemetry_run_id_ != 0) {
                    rt.telemetry_span_id = telemetry::next_span_id();
                    spec.telemetry_run_id = telemetry_run_id_;
                    spec.telemetry_trace_id = telemetry_trace_id_;
                    spec.telemetry_parent_span_id = rt.telemetry_span_id;
                    spec.telemetry_node_id = node.node_id;
                    telemetry::CorrelationContext ctx;
                    ctx.run_id = telemetry_run_id_;
                    ctx.trace_id = telemetry_trace_id_;
                    ctx.parent_span_id = telemetry_run_span_id_;
                    ctx.node_id = node.node_id;
                    auto start_event = telemetry::make_base_event(EF_TELEMETRY_EVENT_NODE_START, ctx);
                    start_event.span_id = rt.telemetry_span_id;
                    start_event.parent_span_id = telemetry_run_span_id_;
                    start_event.status = EF_OK;
                    start_event.task_class = static_cast<uint32_t>(node.task_class);
                    start_event.priority = node.priority;
                    start_event.resource_estimate_bytes = node.resource_estimate_bytes;
                    if (node.resource_estimate_bytes > 0) {
                        start_event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
                    }
                    start_event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
                    if (node.kind == NodeKind::Model) {
                        telemetry::copy_token(start_event.model_digest,
                                              sizeof start_event.model_digest,
                                              node.model.manifest_digest);
                        telemetry::copy_token(start_event.runtime_id,
                                              sizeof start_event.runtime_id, node.model.runtime_id);
                        telemetry::copy_token(start_event.runtime_build,
                                              sizeof start_event.runtime_build,
                                              node.model.runtime_build);
                    }
                    telemetry::record_event(start_event);
                }
                rt.state = NodeState::Running;
                rt.generation = generation_counter++;
                rt.submit_requested = true;
                rt.submit_order = ++submit_order;
                const uint64_t generation = rt.generation;
                NodeWork work = [this, &outcome, &router, node_index, generation]() -> NodeWorkResult {
                    NodeWorkResult work_result;
                    {
                        std::lock_guard<std::mutex> lock(trace_mutex_);
                        outcome.node_work_total++;
                        outcome.node_work_on_scheduler++;
                        outcome.work_thread_ids.push_back(static_cast<uint64_t>(
                            std::hash<std::thread::id>{}(std::this_thread::get_id())));
                    }
                    const PlanNode& current = plan_.nodes[node_index];
                    std::vector<std::shared_ptr<Buffer>> input_buffers;
                    std::vector<bool> input_present(current.inputs.size(), false);
                    std::vector<TensorSpec> input_specs(current.inputs.size());
                    for (size_t port = 0; port < current.inputs.size(); ++port) {
                        const bool is_graph_input =
                            std::find(current.graph_inputs.begin(), current.graph_inputs.end(),
                                      port) != current.graph_inputs.end();
                        if (is_graph_input) {
                            input_present[port] = true;
                            input_specs[port] = current.inputs[port].spec;
                            const uint64_t key = value_key(current.node_id, port);
                            input_buffers.push_back(input_values_.at(key).second);
                        } else {
                            // Find the single DATA edge feeding this port.
                            const PlanEdge* incoming = nullptr;
                            for (size_t edge_index : current.incoming_data) {
                                if (plan_.edges[edge_index].to_port_index ==
                                    static_cast<int>(port)) {
                                    incoming = &plan_.edges[edge_index];
                                    break;
                                }
                            }
                            if (incoming == nullptr) continue;
                            const uint64_t key =
                                value_key(incoming->from_node, incoming->from_port_index);
                            auto value = router.acquire(key);
                            if (value) {
                                input_present[port] = true;
                                input_specs[port] = value->spec;
                                input_buffers.push_back(value->buffer);
                            } else {
                                input_buffers.push_back(nullptr);
                            }
                        }
                    }
                    if (current.kind == NodeKind::Model) {
                        if (!options_.model_executor) {
                            work_result.status = EF_INVALID_STATE;
                            work_result.error = "no model executor";
                            return work_result;
                        }
                        if (!input_present[0] || !input_buffers[0]) {
                            work_result.status = EF_RUNTIME_ERROR;
                            work_result.error = "model input value is missing";
                            return work_result;
                        }
                        PipelineModelExecutor::Request request;
                        request.pin = current.model;
                        request.input_spec = current.inputs[0].spec;
                        request.output_spec = current.outputs[0].spec;
                        request.input = input_buffers[0];
                        std::shared_ptr<Buffer> output;
                        TensorSpec out_spec;
                        std::string error;
                        const ef_status_t status =
                            options_.model_executor->execute(request, &output, &out_spec, &error);
                        if (status != EF_OK) {
                            work_result.status = status;
                            work_result.error = error;
                            return work_result;
                        }
                        if (!output ||
                            output->size() != current.outputs[0].spec.byte_count ||
                            (out_spec.rank != 0 &&
                             !tensor_specs_match(current.outputs[0].spec, out_spec))) {
                            work_result.status = EF_RUNTIME_ERROR;
                            work_result.error = "model output contract mismatch";
                            return work_result;
                        }
                        work_result.status = EF_OK;
                        work_result.output = std::move(output);
                        return work_result;
                    }
                    std::string error;
                    work_result.status = execute_pure_op(
                        current, input_buffers, input_present, input_specs,
                        &work_result.output, &error);
                    work_result.error = error;
                    return work_result;
                };
                SchedulerSubmitResult submitted = options_.scheduler->submit(spec, std::move(work));
                outcome.scheduler_events++;
                if (submitted.status != EF_OK) {
                    rt.handle = 0;
                    rt.state = NodeState::Pending;
                    mark_terminal(node_index, NodeState::Failed, submitted.status,
                                  join_reason("scheduler_rejected", submitted.error.empty()
                                                                        ? submitted.detail
                                                                        : submitted.error));
                    continue;
                }
                active.emplace(node_index,
                               ActiveEntry{submitted.handle, generation, rt.submit_order});
                record_event("submit", node.node_id, EF_PIPELINE_NODE_SUCCEEDED, EF_OK,
                             submitted.detail, scheduler_id, rt.submit_order, 0, "");
            }
        }
        if (active.empty()) {
            // Propagate any pending nodes that were unlocked by the last
            // completions/skips; then mark any residue as skipped (should only
            // happen for corruption/fail-fast/cancel/deadline).
            if (cancel_triggered || deadline_triggered || fail_fast_triggered) {
                for (size_t i = 0; i < plan_.nodes.size(); ++i) {
                    if (runtime[i].state == NodeState::Pending) {
                        const std::string reason = cancel_triggered
                                                       ? "run_cancelled"
                                                       : (deadline_triggered
                                                              ? "run_deadline_exceeded"
                                                              : "fail_fast");
                        const NodeState state = cancel_triggered ? NodeState::Cancelled
                                                                 : NodeState::Skipped;
                        const ef_status_t status = cancel_triggered ? EF_CANCELLED : EF_CANCELLED;
                        mark_terminal(i, state, status, reason);
                    }
                }
            } else {
                const std::vector<size_t> ready = propagate();
                if (!ready.empty()) continue; // submit remaining ready nodes
                for (size_t i = 0; i < plan_.nodes.size(); ++i) {
                    if (runtime[i].state == NodeState::Pending) {
                        mark_terminal(i, NodeState::Skipped, EF_INTERNAL_ERROR,
                                      "dependency_corruption");
                    }
                }
            }
            break;
        }
        uint64_t wait_timeout = 50'000'000ull; // 50 ms slices for cancel/deadline checks
        if (deadline != 0) {
            const uint64_t now3 = steady_now_ns();
            if (now3 >= deadline) wait_timeout = 1;
            else wait_timeout = std::min(wait_timeout, deadline - now3);
        }
        if (cancel_requested_.load()) wait_timeout = std::min<uint64_t>(wait_timeout, 1'000'000ull);
        const std::vector<SchedulerTaskCompletion> completions =
            options_.scheduler->wait_completions(wait_timeout);
        max_live_observed = std::max(max_live_observed, router.live_bytes());
        for (const auto& completion : completions) {
            size_t node_index = plan_.nodes.size();
            ActiveEntry active_entry;
            bool found = false;
            for (auto it = active.begin(); it != active.end(); ++it) {
                if (it->second.handle == completion.handle &&
                    it->second.generation == runtime[it->first].generation) {
                    node_index = it->first;
                    active_entry = it->second;
                    active.erase(it);
                    found = true;
                    break;
                }
            }
            if (!found) {
                // Stale/duplicate completion callback: ignore without mutating
                // any completed/closed run state.
                bool known_handle = false;
                for (const auto& entry : active) {
                    if (entry.second.handle == completion.handle) known_handle = true;
                }
                if (known_handle) {
                    outcome.stale_callback_count++;
                } else {
                    outcome.duplicate_completion_count++;
                }
                record_event("stale_completion", 0, 0, EF_INVALID_STATE,
                             "stale_or_duplicate_callback", scheduler_id, 0, 0, "");
                continue;
            }
            NodeRuntime& rt = runtime[node_index];
            const PlanNode& node = plan_.nodes[node_index];
            rt.completion_order = ++completion_order;
            rt.queue_wait_ns = completion.queue_wait_ns;
            rt.service_ns = completion.service_ns;
            options_.scheduler->release(completion.handle);
            std::string output_digest;
            if (completion.status == EF_OK) {
                const bool output_ok =
                    completion.output &&
                    completion.output->size() == node.outputs[0].spec.byte_count;
                if (!output_ok) {
                    mark_terminal(node_index, NodeState::Failed, EF_RUNTIME_ERROR,
                                  "output_contract_mismatch");
                } else {
                    output_digest = buffer_digest(completion.output);
                    uint32_t consumer_count = 0;
                    for (size_t edge_index : node.outgoing_data) {
                        const PlanEdge& edge = plan_.edges[edge_index];
                        if (runtime[edge.to_node_index].state == NodeState::Pending) {
                            consumer_count++;
                        }
                    }
                    for (size_t edge_index : node.outgoing_condition) {
                        const PlanEdge& edge = plan_.edges[edge_index];
                        if (runtime[edge.to_node_index].state == NodeState::Pending) {
                            consumer_count++;
                        }
                    }
                    const bool retain =
                        find_output_for_node(node_index, 0);
                    std::string publish_error;
                    const ef_status_t publish_status = router.publish(
                        value_key(node.node_id, 0), node.outputs[0].spec, completion.output,
                        consumer_count, retain, &publish_error);
                    if (publish_status != EF_OK) {
                        mark_terminal(node_index, NodeState::Failed, publish_status,
                                      join_reason("intermediate_budget", publish_error));
                    } else {
                        rt.state = NodeState::Succeeded;
                        rt.result_status = EF_OK;
                        rt.reason = "completed";
                        release_node_inputs(node_index);
                        record_node_terminal(node_index);
                    }
                }
            } else if (completion.status == EF_TIMEOUT) {
                mark_terminal(node_index, NodeState::Failed, EF_TIMEOUT,
                              completion.reason.empty() ? "deadline_expired" : completion.reason);
            } else if (completion.status == EF_CANCELLED) {
                mark_terminal(node_index, NodeState::Cancelled, EF_CANCELLED,
                              completion.reason.empty() ? "cancelled" : completion.reason);
            } else {
                mark_terminal(node_index, NodeState::Failed, completion.status,
                              completion.reason.empty() ? "node_failed" : completion.reason);
            }
            record_event("complete", node.node_id, 0, completion.status, completion.reason,
                         scheduler_id, active_entry.submit_order, rt.completion_order,
                         output_digest);
        }
    }

    // Terminal run status policy (A05).
    bool any_failed = false;
    bool any_cancelled = false;
    bool all_skipped = true;
    bool tolerant_only = true;
    ef_status_t first_failure_status = EF_OK;
    std::string first_failure_reason;
    for (size_t i = 0; i < plan_.nodes.size(); ++i) {
        const NodeRuntime& rt = runtime[i];
        if (rt.state == NodeState::Failed) {
            any_failed = true;
            if (first_failure_status == EF_OK) {
                first_failure_status = rt.result_status == EF_OK ? EF_RUNTIME_ERROR
                                                                 : rt.result_status;
                first_failure_reason = rt.reason;
            }
            if (plan_.nodes[i].effective_failure_policy != FailurePolicy::Tolerate) {
                tolerant_only = false;
            }
        }
        if (rt.state == NodeState::Cancelled) any_cancelled = true;
        (void)all_skipped;
    }
    bool any_output_succeeded = false;
    for (const auto& output : plan_.outputs) {
        if (runtime[output.node_index].state == NodeState::Succeeded) {
            any_output_succeeded = true;
            break;
        }
    }
    if (cancel_triggered) {
        outcome.run_status = EF_PIPELINE_RUN_CANCELLED;
        outcome.result_status = EF_CANCELLED;
        outcome.reason = "run_cancelled";
    } else if (deadline_triggered) {
        outcome.run_status = EF_PIPELINE_RUN_DEADLINE_EXCEEDED;
        outcome.result_status = EF_TIMEOUT;
        outcome.reason = "run_deadline_exceeded";
    } else if (any_failed) {
        if (tolerant_only && any_output_succeeded) {
            outcome.run_status = EF_PIPELINE_RUN_PARTIAL_SUCCESS;
            outcome.result_status = EF_OK;
            outcome.reason = "tolerated_failure";
        } else {
            outcome.run_status = EF_PIPELINE_RUN_FAILED;
            outcome.result_status =
                first_failure_status == EF_OK ? EF_RUNTIME_ERROR : first_failure_status;
            outcome.reason = first_failure_reason.empty() ? "node_failed" : first_failure_reason;
        }
    } else if (any_cancelled) {
        outcome.run_status = EF_PIPELINE_RUN_CANCELLED;
        outcome.result_status = EF_CANCELLED;
        outcome.reason = "node_cancelled";
    } else if (!any_output_succeeded) {
        outcome.run_status = EF_PIPELINE_RUN_SKIPPED;
        outcome.result_status = EF_OK;
        outcome.reason = "outputs_skipped";
    } else {
        outcome.run_status = EF_PIPELINE_RUN_COMPLETED;
        outcome.result_status = EF_OK;
        outcome.reason = "completed";
    }

    // Transfer terminal output ownership; release all other intermediates.
    for (size_t i = 0; i < plan_.outputs.size(); ++i) {
        const PlanOutput& output = plan_.outputs[i];
        if (outcome.run_status == EF_PIPELINE_RUN_COMPLETED ||
            outcome.run_status == EF_PIPELINE_RUN_PARTIAL_SUCCESS) {
            if (runtime[output.node_index].state == NodeState::Succeeded) {
                const uint64_t key = value_key(output.node_id, output.port_index);
                auto buffer = router.take_terminal(key);
                if (buffer) {
                    outcome.outputs[i] = buffer;
                    outcome.output_digests[i] = buffer_digest(buffer);
                }
            }
        }
    }
    router.release_all();
    outcome.max_live_intermediate_bytes_observed = max_live_observed;

    for (size_t i = 0; i < plan_.nodes.size(); ++i) {
        const NodeRuntime& rt = runtime[i];
        ef_pipeline_node_status_t& status = outcome.node_statuses[i];
        status.node_id = plan_.nodes[i].node_id;
        switch (rt.state) {
            case NodeState::Succeeded: status.state = EF_PIPELINE_NODE_SUCCEEDED; break;
            case NodeState::Failed: status.state = EF_PIPELINE_NODE_FAILED; break;
            case NodeState::Cancelled: status.state = EF_PIPELINE_NODE_CANCELLED; break;
            default: status.state = EF_PIPELINE_NODE_SKIPPED; break;
        }
        status.result_status = rt.result_status;
        std::memcpy(status.reason, rt.reason.data(),
                    std::min(rt.reason.size(), sizeof(status.reason) - 1));
        status.reason[std::min(rt.reason.size(), sizeof(status.reason) - 1)] = '\0';
        status.queue_wait_ns = rt.queue_wait_ns;
        status.service_ns = rt.service_ns;
        status.submit_order = rt.submit_order;
        status.completion_order = rt.completion_order;
    }
    record_event("run_terminal", 0, outcome.run_status, outcome.result_status, outcome.reason,
                 scheduler_id, 0, 0, "");
    if (telemetry::enabled() && telemetry_run_id_ != 0) {
        telemetry::CorrelationContext ctx;
        ctx.run_id = telemetry_run_id_;
        ctx.trace_id = telemetry_trace_id_;
        ctx.parent_span_id = 0;
        auto end_event = telemetry::make_base_event(EF_TELEMETRY_EVENT_RUN_END, ctx);
        end_event.span_id = telemetry_run_span_id_;
        end_event.parent_span_id = 0;
        end_event.run_status = static_cast<uint32_t>(outcome.run_status);
        end_event.status = outcome.result_status;
        end_event.reason_code = telemetry_reason_from_string(outcome.reason);
        end_event.duration_ns = steady_now_ns() > start_ns ? steady_now_ns() - start_ns : 0;
        if (outcome.run_status == EF_PIPELINE_RUN_PARTIAL_SUCCESS) {
            end_event.flags |= EF_TELEMETRY_EVENT_FLAG_PARTIAL;
        }
        end_event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
        telemetry::record_event(end_event);
    }

    // Canonical replay trace hash: excludes scheduler pointer identity/timing so
    // fixed traces replay to the same digest; IDs/states/reasons/output digests
    // are included (privacy-safe: no raw inputs/outputs).
    {
        std::lock_guard<std::mutex> lock(trace_mutex_);
        outcome.trace = trace_;
        std::ostringstream canonical;
        for (const auto& event : trace_) {
            canonical << event.sequence << '|' << event.kind << '|' << event.node_id << '|'
                      << event.state << '|' << event.result_status << '|' << event.reason << '|'
                      << event.submit_order << '|' << event.completion_order << '|'
                      << event.output_digest << '\n';
        }
        const std::string text = canonical.str();
        model::Sha256 hash;
        hash.update(text.data(), text.size());
        outcome.replay_trace_sha256 = hash.hex_digest();
    }
    outcome.router_published = router.total_published();
    outcome.router_released_values = router.total_released();
    return outcome;
}

}  // namespace edgeflow::pipeline
