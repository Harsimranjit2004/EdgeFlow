#pragma once

#include <edgeflow/ef_pipeline.h>

#include "buffer/buffer.h"
#include "scheduler/scheduler.h"
#include "tensor/tensor_spec.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace edgeflow::pipeline {

enum class NodeKind : int32_t {
    Model = EF_PIPELINE_NODE_MODEL,
    Op = EF_PIPELINE_NODE_OP,
    Aggregate = EF_PIPELINE_NODE_AGGREGATE,
};

enum class EdgeKind : int32_t {
    Data = EF_PIPELINE_EDGE_DATA,
    Condition = EF_PIPELINE_EDGE_CONDITION,
};

enum class Condition : int32_t {
    Always = EF_PIPELINE_CONDITION_ALWAYS,
    True = EF_PIPELINE_CONDITION_TRUE,
    False = EF_PIPELINE_CONDITION_FALSE,
};

enum class FailurePolicy : int32_t {
    Inherit = EF_PIPELINE_FAILURE_INHERIT,
    FailFast = EF_PIPELINE_FAILURE_FAIL_FAST,
    AllowIndependent = EF_PIPELINE_FAILURE_ALLOW_INDEPENDENT,
    Tolerate = EF_PIPELINE_FAILURE_TOLERATE,
};

enum class AggregationPolicy : int32_t {
    None = EF_PIPELINE_AGGREGATION_NONE,
    RequireAll = EF_PIPELINE_AGGREGATION_REQUIRE_ALL,
    AllowSkipped = EF_PIPELINE_AGGREGATION_ALLOW_SKIPPED,
};

struct Port {
    std::string port_id;
    bool is_input = true;
    ef_dtype_t dtype = EF_DTYPE_UNKNOWN;
    TensorSpec spec;
};

struct ModelPin {
    std::string model_id;
    int64_t version = 0;
    std::string variant;
    std::string manifest_digest;
    // Filled from the verified compile fact / capability snapshot (M3 pin).
    std::string runtime_id;
    std::string runtime_version;
    std::string runtime_build;
    std::string capability_snapshot_key;
};

struct Node {
    uint32_t node_id = 0;
    std::string name;
    NodeKind kind = NodeKind::Op;
    FailurePolicy failure_policy = FailurePolicy::Inherit;
    AggregationPolicy aggregation_policy = AggregationPolicy::None;
    int32_t task_class = EF_TASK_CLASS_INTERACTIVE;
    int32_t priority = 0;
    uint64_t deadline_offset_ns = 0;
    uint64_t resource_estimate_bytes = 0;
    ModelPin model;
    std::string op_name;
    float params[EF_PIPELINE_MAX_PARAMS] = {0.0f, 0.0f, 0.0f, 0.0f};
    uint32_t param_count = 0;
    std::vector<Port> ports; // declaration order preserved (aggregation order)
};

struct Edge {
    uint32_t from_node = 0;
    std::string from_port;
    uint32_t to_node = 0;
    std::string to_port;
    EdgeKind kind = EdgeKind::Data;
    Condition condition = Condition::Always;
};

struct OutputRef {
    uint32_t node_id = 0;
    std::string port_id;
};

struct Descriptor {
    std::string pipeline_id;
    uint64_t pipeline_version = 0;
    uint32_t schema_version = EF_PIPELINE_SCHEMA_VERSION;
    FailurePolicy failure_policy = FailurePolicy::FailFast;
    uint32_t flags = 0;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<OutputRef> outputs;
    std::vector<unsigned char> metadata;
};

struct ModelFact {
    ModelPin pin;
    uint32_t trusted = 0;
    uint32_t compatible = 0;
    uint32_t stale = 0;
};

struct CompileContext {
    bool has_capabilities = false;
    std::string runtime_id;
    std::string runtime_version;
    std::string runtime_build;
    std::string capability_snapshot_key;
    std::vector<ModelFact> model_facts;
    uint64_t resource_limit_bytes = 0;
};

struct PlanDiagnostic {
    ef_status_t status = EF_OK;
    ef_pipeline_diagnostic_code_t code = EF_PIPELINE_DIAG_OK;
    std::string message;
    std::string cycle_witness;
    uint32_t node_id = 0;
};

struct PlanEdge {
    size_t edge_index = 0;
    EdgeKind kind = EdgeKind::Data;
    Condition condition = Condition::Always;
    uint32_t from_node = 0;
    uint32_t to_node = 0;
    size_t from_node_index = 0;
    size_t to_node_index = 0;
    size_t from_port_index = 0; // index in from node's output port list
    int to_port_index = -1; // index in to node's input ports; -1 for condition edge
};

struct PlanNode {
    uint64_t node_id = 0;
    NodeKind kind = NodeKind::Model;
    FailurePolicy effective_failure_policy = FailurePolicy::FailFast;
    AggregationPolicy aggregation_policy = AggregationPolicy::None;
    int32_t task_class = EF_TASK_CLASS_INTERACTIVE;
    int32_t priority = 0;
    uint64_t deadline_offset_ns = 0;
    uint64_t resource_estimate_bytes = 0;
    ModelPin model;
    std::string op_name;
    float params[EF_PIPELINE_MAX_PARAMS] = {0.0f, 0.0f, 0.0f, 0.0f};
    uint32_t param_count = 0;
    std::vector<Port> inputs;
    std::vector<Port> outputs;
    std::vector<size_t> incoming_data; // plan edge indices
    std::vector<size_t> incoming_condition;
    std::vector<size_t> outgoing_data;
    std::vector<size_t> outgoing_condition;
    std::vector<size_t> graph_inputs; // input port indices with no DATA incoming edge
};

struct PlanOutput {
    uint32_t node_id = 0;
    size_t node_index = 0;
    size_t port_index = 0;
    std::string port_id;
};

struct CompiledPlan {
    Descriptor descriptor;
    std::vector<PlanNode> nodes; // deterministic topological order
    std::vector<PlanEdge> edges;
    std::vector<PlanOutput> outputs;
    std::unordered_map<uint32_t, size_t> node_index_by_id;
    uint64_t total_resource_estimate = 0;
    std::string canonical_text;
    std::string digest;
};

struct CompileResult {
    ef_status_t status = EF_OK;
    PlanDiagnostic diagnostic;
    std::shared_ptr<CompiledPlan> plan;
};

CompileResult compile_pipeline(const Descriptor& descriptor, const CompileContext& context);
std::string plan_canonical_text(const CompiledPlan& plan);

// ---------- Values / router (A04) ----------

struct GraphValue {
    TensorSpec spec;
    std::shared_ptr<Buffer> buffer;
    std::string contract_id;
    uint32_t remaining_consumers = 0;
    bool retained_for_output = false;
    bool published = false;
};

class ValueRouter {
public:
    ValueRouter(uint64_t max_live_bytes, uint32_t max_live_values);
    ~ValueRouter();
    void set_limits(uint64_t max_live_bytes, uint32_t max_live_values);
    ef_status_t publish(
        uint64_t value_key, // (node_id << 32) | port_index
        const TensorSpec& spec,
        std::shared_ptr<Buffer> buffer,
        uint32_t consumer_count,
        bool retain_for_output,
        std::string* error);
    std::shared_ptr<GraphValue> acquire(uint64_t value_key);
    bool release_consumer(uint64_t value_key, std::string* error);
    void retain_for_output(uint64_t value_key);
    std::shared_ptr<Buffer> take_terminal(uint64_t value_key);
    void release_all();
    uint64_t live_bytes() const { return live_bytes_; }
    uint32_t live_values() const { return live_values_; }
    uint64_t total_published() const { return total_published_; }
    uint64_t total_released() const { return total_released_; }
    bool value_available(uint64_t value_key) const;

private:
    static uint64_t key(uint32_t node_id, size_t port_index) {
        return (static_cast<uint64_t>(node_id) << 32) | static_cast<uint32_t>(port_index);
    }
    mutable std::mutex mutex_;
    uint64_t max_live_bytes_ = 0;
    uint32_t max_live_values_ = 0;
    uint64_t live_bytes_ = 0;
    uint32_t live_values_ = 0;
    uint64_t total_published_ = 0;
    uint64_t total_released_ = 0;
    std::unordered_map<uint64_t, GraphValue> values_;
};

uint64_t value_key(uint32_t node_id, size_t port_index);
TensorSpec make_spec(ef_dtype_t dtype, uint32_t rank, const uint64_t* dims);
size_t dtype_size(ef_dtype_t dtype);
std::string spec_digest(const TensorSpec& spec);

// ---------- Execution (A03/A05) ----------

struct NodeWorkResult {
    ef_status_t status = EF_OK;
    std::shared_ptr<Buffer> output;
    std::string error;
};

using NodeWork = std::function<NodeWorkResult()>;

struct SchedulerTaskSpec {
    std::string request_id;
    int32_t task_class = EF_TASK_CLASS_INTERACTIVE;
    int32_t priority = 0;
    uint64_t deadline_offset_ns = 0;
    uint64_t resource_bytes = 0;
    bool cancel_supported = false;
    uint64_t telemetry_run_id = 0;
    uint64_t telemetry_trace_id = 0;
    uint64_t telemetry_parent_span_id = 0;
    uint64_t telemetry_node_id = 0;
};

struct SchedulerSubmitResult {
    ef_status_t status = EF_OK;
    uint64_t handle = 0; // adapter-owned token
    uint32_t outcome = 0;
    uint32_t reason = 0;
    std::string detail;
    std::string error;
};

struct SchedulerTaskCompletion {
    uint64_t handle = 0;
    ef_status_t status = EF_OK; // terminal task result (EF_OK completed, EF_CANCELLED, EF_TIMEOUT, other)
    std::shared_ptr<Buffer> output;
    std::string reason;
    uint64_t queue_wait_ns = 0;
    uint64_t service_ns = 0;
};

// Execution depends only on this seam so deterministic fake schedulers can be
// injected in tests; the production adapter always wraps the one global M5
// scheduler and never creates threads.
class PipelineScheduler {
public:
    virtual ~PipelineScheduler() = default;
    virtual uint64_t scheduler_id() const = 0;
    virtual SchedulerSubmitResult submit(const SchedulerTaskSpec& spec, NodeWork work) = 0;
    virtual void cancel(uint64_t handle) = 0;
    virtual void release(uint64_t handle) = 0;
    // Blocks up to timeout_ns for at least one terminal completion; returns
    // completed events (possibly empty on timeout). Must not call back into
    // coordinator state on scheduler threads.
    virtual std::vector<SchedulerTaskCompletion> wait_completions(uint64_t timeout_ns) = 0;
};

class PipelineModelExecutor {
public:
    struct Request {
        ModelPin pin;
        TensorSpec input_spec;
        TensorSpec output_spec;
        std::shared_ptr<Buffer> input;
    };
    virtual ~PipelineModelExecutor() = default;
    virtual ef_status_t execute(
        const Request& request,
        std::shared_ptr<Buffer>* out_output,
        TensorSpec* out_spec,
        std::string* error) = 0;
};

struct RunOptions {
    std::shared_ptr<PipelineScheduler> scheduler;
    std::shared_ptr<PipelineModelExecutor> model_executor;
    std::vector<std::pair<std::pair<uint32_t, std::string>, std::pair<TensorSpec, std::shared_ptr<Buffer>>>> inputs;
    uint64_t deadline_offset_ns = 0;
    uint32_t max_inflight_nodes = 4;
    uint64_t max_live_intermediate_bytes = EF_PIPELINE_DEFAULT_MAX_LIVE_INTERMEDIATE_BYTES;
    uint32_t max_live_values = EF_PIPELINE_MAX_LIVE_VALUES_DEFAULT;
};

struct TraceEvent {
    uint64_t sequence = 0;
    std::string kind;
    uint32_t node_id = 0;
    uint32_t state = 0;
    ef_status_t result_status = EF_OK;
    std::string reason;
    uint64_t scheduler_id = 0;
    uint32_t submit_order = 0;
    uint32_t completion_order = 0;
    std::string output_digest;
};

struct RunOutcome {
    ef_pipeline_run_status_t run_status = EF_PIPELINE_RUN_FAILED;
    ef_status_t result_status = EF_RUNTIME_ERROR;
    std::string reason;
    std::vector<ef_pipeline_node_status_t> node_statuses;
    std::vector<std::shared_ptr<Buffer>> outputs; // descriptor order; null when missing
    std::vector<std::string> output_digests;
    std::vector<TraceEvent> trace;
    uint64_t scheduler_events = 0;
    uint64_t node_work_on_scheduler = 0;
    uint64_t node_work_total = 0;
    uint64_t stale_callback_count = 0;
    uint64_t duplicate_completion_count = 0;
    uint64_t router_published = 0;
    uint64_t router_released_values = 0;
    uint64_t max_live_intermediate_bytes_observed = 0;
    std::string replay_trace_sha256;
    uint64_t coordinator_thread_id = 0;
    std::vector<uint64_t> work_thread_ids;
};

class PipelineRun {
public:
    PipelineRun(CompiledPlan plan, RunOptions options);
    ~PipelineRun();
    ef_status_t validate(std::string* error);
    RunOutcome execute();
    void request_cancel();
    bool cancel_requested() const { return cancel_requested_.load(); }

private:
    void record_event(const std::string& kind, uint32_t node_id, uint32_t state,
                      ef_status_t status, const std::string& reason, uint64_t scheduler_id,
                      uint32_t submit_order, uint32_t completion_order,
                      const std::string& output_digest);

    CompiledPlan plan_;
    RunOptions options_;
    std::atomic<bool> cancel_requested_{false};
    std::unordered_map<uint64_t, std::pair<TensorSpec, std::shared_ptr<Buffer>>> input_values_;
    std::unordered_map<std::string, std::shared_ptr<void>> resolved_sessions_; // opaque adapter binding
    std::mutex trace_mutex_;
    std::vector<TraceEvent> trace_;
    uint64_t trace_sequence_ = 0;
    uint64_t telemetry_run_id_ = 0;
    uint64_t telemetry_trace_id_ = 0;
    uint64_t telemetry_run_span_id_ = 0;
    bool validated_ = false;
};

// Pure allowlisted op execution on EdgeFlow-owned buffers (deterministic).
ef_status_t execute_pure_op(
    const PlanNode& node,
    const std::vector<std::shared_ptr<Buffer>>& inputs,
    const std::vector<bool>& input_present,
    const std::vector<TensorSpec>& input_specs,
    std::shared_ptr<Buffer>* out_output,
    std::string* error);

// Production M5 adapter (implements PipelineScheduler over the one M5 Scheduler).
class M5PipelineScheduler final : public PipelineScheduler {
public:
    explicit M5PipelineScheduler(std::shared_ptr<scheduler::Scheduler> scheduler);
    uint64_t scheduler_id() const override;
    SchedulerSubmitResult submit(const SchedulerTaskSpec& spec, NodeWork work) override;
    void cancel(uint64_t handle) override;
    void release(uint64_t handle) override;
    std::vector<SchedulerTaskCompletion> wait_completions(uint64_t timeout_ns) override;

private:
    struct ActiveTask {
        std::shared_ptr<scheduler::Task> task;
        NodeWork work;
    };
    std::shared_ptr<scheduler::Scheduler> scheduler_;
    std::mutex mutex_;
    uint64_t next_handle_ = 1;
    std::unordered_map<uint64_t, ActiveTask> active_;
};

}  // namespace edgeflow::pipeline
