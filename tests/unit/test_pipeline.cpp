// M6 host/core unit tests — typed graph schema/compilation, deterministic
// plans, M5 submission orchestration, typed routing/ownership, conditional
// branches/failure policies, cancellation/deadline, fuzzing and negative
// controls (ADR-0023).
#include "pipeline/pipeline_internal.h"

#include "buffer/buffer.h"
#include "model/sha256.h"
#include "resource/accounting.h"
#include "resource/budget.h"
#include "resource/eviction.h"
#include "resource/governor.h"
#include "scheduler/scheduler.h"
#include "tensor/tensor_spec.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <set>
#include <unordered_map>
#include <string>
#include <thread>
#include <vector>

using edgeflow::Buffer;
using edgeflow::TensorSpec;
using namespace edgeflow::pipeline;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

Port make_port(const std::string& id, bool input, ef_dtype_t dtype,
               std::initializer_list<uint64_t> dims) {
    Port port;
    port.port_id = id;
    port.is_input = input;
    port.spec.dtype = dtype;
    port.spec.rank = static_cast<uint32_t>(dims.size());
    uint32_t index = 0;
    std::vector<uint64_t> values;
    for (uint64_t d : dims) values.push_back(d);
    port.spec.element_count = 1;
    for (uint32_t i = 0; i < port.spec.rank; ++i) {
        port.spec.shape[i] = static_cast<int64_t>(values[index]);
        port.spec.strides[i] = port.spec.element_count;
        port.spec.element_count *= static_cast<size_t>(values[index]);
        index++;
    }
    port.spec.byte_count = port.spec.element_count * dtype_size(dtype);
    return port;
}

Node make_model_node(uint32_t id, const std::string& model_id, const Port& in, const Port& out,
                     FailurePolicy failure = FailurePolicy::Inherit) {
    Node node;
    node.node_id = id;
    node.name = "model-" + std::to_string(id);
    node.kind = NodeKind::Model;
    node.failure_policy = failure;
    node.task_class = EF_TASK_CLASS_INTERACTIVE;
    node.priority = 5;
    node.model.model_id = model_id;
    node.model.version = 1;
    node.model.variant = "fp32";
    node.model.manifest_digest = std::string(64, model_id == "bad-model" ? 'c' : (model_id == "good-model" ? 'd' : 'a'));
    node.model.runtime_id = "executorch";
    node.model.runtime_version = "1.5.0";
    node.model.runtime_build = "debug";
    node.model.capability_snapshot_key = std::string(64, 'b');
    node.ports.push_back(in);
    node.ports.push_back(out);
    return node;
}

Node make_op_node(uint32_t id, const std::string& op, const Port& in, const Port& out,
                  std::vector<float> params = {}, FailurePolicy failure = FailurePolicy::Inherit) {
    Node node;
    node.node_id = id;
    node.name = "op-" + std::to_string(id);
    node.kind = NodeKind::Op;
    node.failure_policy = failure;
    node.task_class = EF_TASK_CLASS_INTERACTIVE;
    node.priority = 3;
    node.op_name = op;
    node.param_count = static_cast<uint32_t>(params.size());
    for (size_t i = 0; i < params.size() && i < EF_PIPELINE_MAX_PARAMS; ++i) {
        node.params[i] = params[i];
    }
    node.ports.push_back(in);
    node.ports.push_back(out);
    return node;
}

Node make_agg_node(uint32_t id, const std::vector<Port>& inputs, const Port& out,
                   AggregationPolicy agg = AggregationPolicy::RequireAll,
                   FailurePolicy failure = FailurePolicy::Inherit) {
    Node node;
    node.node_id = id;
    node.name = "agg-" + std::to_string(id);
    node.kind = NodeKind::Aggregate;
    node.failure_policy = failure;
    node.aggregation_policy = agg;
    node.task_class = EF_TASK_CLASS_INTERACTIVE;
    node.priority = 2;
    node.op_name = "sum";
    for (const auto& in : inputs) node.ports.push_back(in);
    node.ports.push_back(out);
    return node;
}

Edge make_data_edge(uint32_t from, const std::string& from_port, uint32_t to,
                    const std::string& to_port) {
    Edge edge;
    edge.from_node = from;
    edge.from_port = from_port;
    edge.to_node = to;
    edge.to_port = to_port;
    edge.kind = EdgeKind::Data;
    edge.condition = Condition::Always;
    return edge;
}

Edge make_condition_edge(uint32_t from, const std::string& from_port, uint32_t to,
                         Condition condition) {
    Edge edge;
    edge.from_node = from;
    edge.from_port = from_port;
    edge.to_node = to;
    edge.to_port = "";
    edge.kind = EdgeKind::Condition;
    edge.condition = condition;
    return edge;
}

CompileContext valid_context() {
    CompileContext context;
    context.resource_limit_bytes = 10'000'000;
    context.has_capabilities = true;
    context.runtime_id = "executorch";
    context.runtime_version = "1.5.0";
    context.runtime_build = "debug";
    context.capability_snapshot_key = std::string(64, 'b');
    ModelFact fact;
    fact.pin.model_id = "tinycnn";
    fact.pin.version = 1;
    fact.pin.variant = "fp32";
    fact.pin.manifest_digest = std::string(64, 'a');
    fact.pin.runtime_id = "executorch";
    fact.pin.runtime_version = "1.5.0";
    fact.pin.runtime_build = "debug";
    fact.pin.capability_snapshot_key = std::string(64, 'b');
    fact.trusted = 1;
    fact.compatible = 1;
    fact.stale = 0;
    context.model_facts.push_back(fact);
    ModelFact failing = fact;
    failing.pin.model_id = "bad-model";
    failing.pin.manifest_digest = std::string(64, 'c');
    context.model_facts.push_back(failing);
    ModelFact good = fact;
    good.pin.model_id = "good-model";
    good.pin.manifest_digest = std::string(64, 'd');
    context.model_facts.push_back(good);
    return context;
}

Descriptor base_chain_descriptor() {
    Descriptor descriptor;
    descriptor.pipeline_id = "unit.chain";
    descriptor.pipeline_version = 1;
    descriptor.schema_version = EF_PIPELINE_SCHEMA_VERSION;
    descriptor.failure_policy = FailurePolicy::FailFast;
    const Port f32_in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 4});
    const Port f32_mid_out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 4});
    const Port f32_mid_in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 4});
    Node model = make_model_node(1, "tinycnn", f32_in, f32_mid_out);
    Node scale = make_op_node(2, "scale_bias", f32_mid_in, f32_mid_out, {2.0f, 1.0f});
    scale.ports[0].port_id = "in";
    scale.ports[1].port_id = "out";
    descriptor.nodes = {model, scale};
    descriptor.edges = {make_data_edge(1, "out", 2, "in")};
    descriptor.outputs = {{2, "out"}};
    return descriptor;
}

std::shared_ptr<CompiledPlan> must_compile(const Descriptor& descriptor,
                                           const CompileContext& context,
                                           PlanDiagnostic* out_diag = nullptr) {
    CompileResult result = compile_pipeline(descriptor, context);
    if (out_diag) *out_diag = result.diagnostic;
    if (result.status != EF_OK) {
        if (out_diag == nullptr) {
            std::fprintf(stderr, "compile diagnostic code=%d status=%d node=%u msg=%s\n",
                         static_cast<int>(result.diagnostic.code),
                         static_cast<int>(result.diagnostic.status),
                         result.diagnostic.node_id, result.diagnostic.message.c_str());
        }
        return nullptr;
    }
    return result.plan;
}

std::string pin_key(const ModelPin& pin) {
    return pin.model_id + "|" + std::to_string(pin.version) + "|" + pin.variant + "|" +
           pin.manifest_digest;
}

class FakeModelExecutor final : public PipelineModelExecutor {
public:
    std::mutex mutex;
    std::vector<std::string> calls;

    ef_status_t execute(const Request& request, std::shared_ptr<Buffer>* out_output,
                        TensorSpec* out_spec, std::string* error) override {
        {
            std::lock_guard<std::mutex> lock(mutex);
            calls.push_back(request.pin.model_id);
        }
        if (request.pin.model_id == "bad-model") {
            if (error) *error = "injected model failure";
            return EF_RUNTIME_ERROR;
        }
        if (request.output_spec.byte_count == 0) {
            if (error) *error = "bad output contract";
            return EF_INVALID_ARGUMENT;
        }
        auto output = Buffer::allocate(request.output_spec.byte_count);
        if (!output) return EF_OUT_OF_MEMORY;
        const size_t count = request.output_spec.byte_count / sizeof(float);
        const auto* source = reinterpret_cast<const float*>(request.input->data());
        auto* destination = reinterpret_cast<float*>(edgeflow::BufferAccess::mutable_data(*output));
        const size_t input_count = request.input->size() / sizeof(float);
        for (size_t i = 0; i < count; ++i) {
            destination[i] = input_count == 0 ? 0.0f : source[i % input_count] + 10.0f;
        }
        *out_output = std::move(output);
        if (out_spec) *out_spec = request.output_spec;
        return EF_OK;
    }
};

class FakeScheduler final : public PipelineScheduler {
public:
    struct Task {
        uint64_t handle = 0;
        SchedulerTaskSpec spec;
        NodeWork work;
        enum class State { Queued, Running, Succeeded, Failed, Cancelled } state = State::Queued;
        ef_status_t result_status = EF_OK;
        std::shared_ptr<Buffer> output;
        std::string reason;
        bool delivered = false;
        bool cancel_requested = false;
        uint64_t queue_wait_ns = 0;
        uint64_t service_ns = 0;
    };

    FakeScheduler(uint64_t id, bool auto_run) : id_(id), auto_run_(auto_run) {}

    uint64_t scheduler_id() const override { return id_; }

    SchedulerSubmitResult submit(const SchedulerTaskSpec& spec, NodeWork work) override {
        std::lock_guard<std::mutex> lock(mutex_);
        submissions_.push_back(spec.request_id);
        if (reject_next_ > 0) {
            reject_next_--;
            SchedulerSubmitResult result;
            result.status = reject_status_;
            result.reason = EF_SCHEDULER_REASON_QUEUE_FULL;
            result.detail = "injected scheduler rejection";
            result.error = "scheduler rejected";
            return result;
        }
        const uint64_t handle = next_handle_++;
        Task task;
        task.handle = handle;
        task.spec = spec;
        task.work = std::move(work);
        tasks_[handle] = std::move(task);
        order_.push_back(handle);
        outstanding_++;
        if (outstanding_ > max_outstanding_) max_outstanding_ = outstanding_;
        cv_.notify_all();
        SchedulerSubmitResult result;
        result.handle = handle;
        result.outcome = EF_SCHEDULER_OUTCOME_ADMIT;
        result.reason = EF_SCHEDULER_REASON_NONE;
        return result;
    }

    void cancel(uint64_t handle) override {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(handle);
        if (it == tasks_.end()) return;
        Task& task = it->second;
        if (task.state == Task::State::Queued) {
            task.state = Task::State::Cancelled;
            task.result_status = EF_CANCELLED;
            task.reason = "cancelled_before_dispatch";
            cancelled_.push_back(handle);
            cv_.notify_all();
        } else if (task.state == Task::State::Running) {
            task.cancel_requested = true;
            task.reason = "cancellation_pending";
            cancel_requested_handles_.push_back(handle);
            cv_.notify_all();
        }
    }

    void release(uint64_t handle) override {
        std::lock_guard<std::mutex> lock(mutex_);
        released_.insert(handle);
    }

    std::vector<SchedulerTaskCompletion> wait_completions(uint64_t timeout_ns) override {
        std::unique_lock<std::mutex> lock(mutex_);
        if (auto_run_) {
            const auto deadline = std::chrono::steady_clock::now() +
                                  std::chrono::nanoseconds(timeout_ns);
            for (;;) {
                auto deliverable = collect_deliverable_locked();
                if (!deliverable.empty()) return deliverable;
                uint64_t next = 0;
                if (!script_.empty()) {
                    for (uint64_t candidate : script_) {
                        const auto it = tasks_.find(candidate);
                        if (it != tasks_.end() && it->second.state == Task::State::Queued &&
                            !it->second.delivered) {
                            next = candidate;
                            script_.erase(std::remove(script_.begin(), script_.end(), candidate),
                                          script_.end());
                            break;
                        }
                    }
                }
                if (next == 0) {
                    for (uint64_t handle : order_) {
                        auto& t = tasks_[handle];
                        if (t.state == Task::State::Queued && !t.delivered) {
                            next = handle;
                            break;
                        }
                    }
                }
                if (next == 0) {
                    if (cv_.wait_until(lock, deadline) == std::cv_status::timeout) {
                        return collect_deliverable_locked();
                    }
                    continue;
                }
                Task& task = tasks_[next];
                task.state = Task::State::Running;
                NodeWork work = task.work;
                lock.unlock();
                NodeWorkResult result = work ? work() : NodeWorkResult{};
                lock.lock();
                apply_work_result_locked(task, result);
                cv_.notify_all();
            }
        }
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::nanoseconds(timeout_ns);
        for (;;) {
            auto deliverable = collect_deliverable_locked();
            if (!deliverable.empty()) return deliverable;
            if (cv_.wait_until(lock, deadline) == std::cv_status::timeout) {
                return collect_deliverable_locked();
            }
        }
    }

    int reject_next_ = 0;
    ef_status_t reject_status_ = EF_QUOTA;
    bool duplicate_next_completion_ = false;
    std::vector<SchedulerTaskCompletion> extra_completions_;

    std::vector<std::string> submissions() {
        std::lock_guard<std::mutex> lock(mutex_);
        return submissions_;
    }
    uint64_t max_outstanding() {
        std::lock_guard<std::mutex> lock(mutex_);
        return max_outstanding_;
    }
    uint64_t submission_count() {
        std::lock_guard<std::mutex> lock(mutex_);
        return submissions_.size();
    }
    size_t cancel_call_count() {
        std::lock_guard<std::mutex> lock(mutex_);
        return cancelled_.size() + cancel_requested_handles_.size();
    }
    bool wait_for_submissions(size_t count, int timeout_ms = 3000) {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                            [&]() { return tasks_.size() >= count; });
    }
    std::vector<uint64_t> handles() {
        std::lock_guard<std::mutex> lock(mutex_);
        return order_;
    }
    void begin(uint64_t handle) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& task = tasks_.at(handle);
        if (task.state == Task::State::Queued) task.state = Task::State::Running;
        cv_.notify_all();
    }
    void finish(uint64_t handle, bool as_cancelled = false,
                ef_status_t cancelled_status = EF_CANCELLED) {
        std::unique_lock<std::mutex> lock(mutex_);
        Task& task = tasks_.at(handle);
        if (as_cancelled) {
            task.state = Task::State::Cancelled;
            task.result_status = cancelled_status;
            task.reason = "completed_cancelled";
            cv_.notify_all();
            return;
        }
        if (task.state == Task::State::Queued) task.state = Task::State::Running;
        NodeWork work = task.work;
        lock.unlock();
        NodeWorkResult result = work ? work() : NodeWorkResult{};
        lock.lock();
        apply_work_result_locked(task, result);
        cv_.notify_all();
    }
    bool wait_for_cancel_requested(uint64_t handle, int timeout_ms = 3000) {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&]() {
            const auto it = tasks_.find(handle);
            return it != tasks_.end() && it->second.cancel_requested;
        });
    }
    void set_script(std::vector<uint64_t> script) {
        std::lock_guard<std::mutex> lock(mutex_);
        script_ = std::move(script);
    }

private:
    void apply_work_result_locked(Task& task, NodeWorkResult& result) {
        if (task.cancel_requested) {
            task.state = Task::State::Cancelled;
            task.result_status = EF_CANCELLED;
            task.reason = task.spec.cancel_supported ? "cancelled_cooperative" : "cancelled_pending";
            task.output.reset();
        } else if (result.status == EF_OK) {
            task.state = Task::State::Succeeded;
            task.result_status = EF_OK;
            task.output = std::move(result.output);
            task.reason = "completed";
        } else {
            task.state = Task::State::Failed;
            task.result_status = result.status;
            task.reason = result.error;
            task.output.reset();
        }
    }
    std::vector<SchedulerTaskCompletion> collect_deliverable_locked() {
        std::vector<SchedulerTaskCompletion> out = std::move(extra_completions_);
        extra_completions_.clear();
        std::vector<uint64_t> candidates;
        if (!script_.empty()) {
            for (uint64_t h : script_) candidates.push_back(h);
        }
        for (uint64_t h : order_) candidates.push_back(h);
        std::set<uint64_t> added;
        for (uint64_t handle : candidates) {
            if (!added.insert(handle).second) continue;
            const auto it = tasks_.find(handle);
            if (it == tasks_.end()) continue;
            Task& task = it->second;
            if (task.delivered) continue;
            if (task.state != Task::State::Succeeded && task.state != Task::State::Failed &&
                task.state != Task::State::Cancelled) {
                continue;
            }
            task.delivered = true;
            outstanding_--;
            SchedulerTaskCompletion completion;
            completion.handle = handle;
            completion.queue_wait_ns = task.queue_wait_ns;
            completion.service_ns = task.service_ns;
            completion.reason = task.reason;
            if (task.state == Task::State::Succeeded) {
                completion.status = EF_OK;
                completion.output = task.output;
            } else if (task.state == Task::State::Cancelled) {
                completion.status = task.result_status == EF_TIMEOUT ? EF_TIMEOUT : EF_CANCELLED;
            } else {
                completion.status = task.result_status;
            }
            out.push_back(completion);
            if (duplicate_next_completion_) {
                out.push_back(completion);
                duplicate_next_completion_ = false;
            }
            if (!out.empty()) break; // deterministic one task per poll unless extras/duplicate
        }
        if (!script_.empty()) {
            script_.erase(std::remove_if(script_.begin(), script_.end(),
                                         [&](uint64_t h) {
                                             const auto it = tasks_.find(h);
                                             return it == tasks_.end() || it->second.delivered;
                                         }),
                          script_.end());
        }
        return out;
    }

    uint64_t id_;
    bool auto_run_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    uint64_t next_handle_ = 1;
    std::unordered_map<uint64_t, Task> tasks_;
    std::vector<uint64_t> order_;
    std::vector<uint64_t> script_;
    std::vector<std::string> submissions_;
    std::vector<uint64_t> cancelled_;
    std::vector<uint64_t> cancel_requested_handles_;
    std::set<uint64_t> released_;
    uint64_t outstanding_ = 0;
    uint64_t max_outstanding_ = 0;
};

RunOptions base_run_options(std::shared_ptr<PipelineScheduler> scheduler) {
    RunOptions options;
    options.scheduler = scheduler;
    options.max_inflight_nodes = 4;
    options.max_live_intermediate_bytes = 1024 * 1024;
    options.max_live_values = 32;
    return options;
}

void add_input(RunOptions* options, uint32_t node_id, const std::string& port_id,
               const TensorSpec& spec, const std::vector<float>& values) {
    auto buffer = Buffer::allocate(spec.byte_count);
    std::memcpy(edgeflow::BufferAccess::mutable_data(*buffer), values.data(),
                std::min(values.size() * sizeof(float), spec.byte_count));
    options->inputs.push_back({{node_id, port_id}, {spec, buffer}});
}

void add_int_input(RunOptions* options, uint32_t node_id, const std::string& port_id,
                   const TensorSpec& spec, int32_t value) {
    auto buffer = Buffer::allocate(spec.byte_count);
    std::memcpy(edgeflow::BufferAccess::mutable_data(*buffer), &value, sizeof(value));
    options->inputs.push_back({{node_id, port_id}, {spec, buffer}});
}

bool plan_acyclic(const CompiledPlan& plan) {
    std::vector<int> indeg(plan.nodes.size(), 0);
    std::vector<std::vector<size_t>> adj(plan.nodes.size());
    for (const auto& edge : plan.edges) {
        adj[edge.from_node_index].push_back(edge.to_node_index);
        indeg[edge.to_node_index]++;
    }
    std::queue<size_t> q;
    for (size_t i = 0; i < indeg.size(); ++i) {
        if (indeg[i] == 0) q.push(i);
    }
    size_t seen = 0;
    while (!q.empty()) {
        const size_t u = q.front();
        q.pop();
        seen++;
        for (size_t v : adj[u]) {
            if (--indeg[v] == 0) q.push(v);
        }
    }
    return seen == plan.nodes.size();
}

struct RouterSimEvent {
    std::string kind; // publish/release/take/use
    uint64_t key = 0;
    uint32_t remaining_after = 0;
    uint32_t consumer_count = 0;
};

bool router_sim_invariants_ok(const std::vector<RouterSimEvent>& events) {
    std::unordered_map<uint64_t, uint32_t> remaining;
    std::unordered_map<uint64_t, bool> released;
    for (const auto& event : events) {
        if (event.kind == "publish") {
            if (remaining.count(event.key)) return false;
            remaining[event.key] = event.consumer_count;
            released[event.key] = false;
        } else if (event.kind == "release") {
            auto it = remaining.find(event.key);
            if (it == remaining.end() || it->second == 0) return false;
            it->second--;
            if (it->second == 0) released[event.key] = true;
        } else if (event.kind == "take") {
            auto it = remaining.find(event.key);
            if (it == remaining.end() || !released[event.key]) return false;
        } else if (event.kind == "use") {
            auto it = remaining.find(event.key);
            if (it == remaining.end() || released[event.key]) return false;
        }
    }
    return true;
}

int test_schema_compile_digest_and_fuzz() {
    const CompileContext context = valid_context();
    const Descriptor base = base_chain_descriptor();
    auto plan = must_compile(base, context);
    CHECK(plan != nullptr);
    CHECK(plan->digest.size() == EF_MODEL_DIGEST_HEX);
    CHECK(plan->nodes.size() == 2);
    CHECK(plan->nodes[0].node_id == 1 && plan->nodes[1].node_id == 2);
    CHECK(plan->nodes[0].model.runtime_id == "executorch");
    CHECK(plan->nodes[0].model.capability_snapshot_key == std::string(64, 'b'));
    CHECK(plan_acyclic(*plan));
    auto plan2 = must_compile(base, context);
    CHECK(plan2 != nullptr && plan2->digest == plan->digest);

    // Metadata changes plan identity; schema version unknown rejected.
    Descriptor metadata = base;
    metadata.metadata = {1, 2, 3, 4};
    auto plan_meta = must_compile(metadata, context);
    CHECK(plan_meta != nullptr && plan_meta->digest != plan->digest);
    Descriptor bad_schema = base;
    bad_schema.schema_version = 2;
    PlanDiagnostic diag;
    CHECK(must_compile(bad_schema, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_UNKNOWN_SCHEMA);

    // Changed capability snapshot requires new plan identity.
    CompileContext changed_caps = context;
    changed_caps.capability_snapshot_key = std::string(64, 'e');
    for (auto& fact : changed_caps.model_facts) fact.pin.capability_snapshot_key = std::string(64, 'e');
    auto plan_changed = must_compile(base, changed_caps);
    CHECK(plan_changed != nullptr && plan_changed->digest != plan->digest);

    // Model fact failure modes.
    CompileContext untrusted = context;
    untrusted.model_facts[0].trusted = 0;
    CHECK(must_compile(base, untrusted, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_MODEL_NOT_TRUSTED && diag.status == EF_UNTRUSTED);
    CompileContext incompatible = context;
    incompatible.model_facts[0].compatible = 0;
    CHECK(must_compile(base, incompatible, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_MODEL_INCOMPATIBLE);
    CompileContext stale = context;
    stale.model_facts[0].stale = 1;
    CHECK(must_compile(base, stale, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_MODEL_STALE && diag.status == EF_STALE);
    CompileContext mismatch_caps = context;
    mismatch_caps.capability_snapshot_key = std::string(64, 'f');
    CHECK(must_compile(base, mismatch_caps, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_MODEL_STALE);
    CompileContext no_fact = context;
    no_fact.model_facts.clear();
    CHECK(must_compile(base, no_fact, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_MODEL_PIN_INVALID);

    // Resource over-bound.
    CompileContext tight = context;
    tight.resource_limit_bytes = 10;
    Descriptor heavy = base;
    heavy.nodes[0].resource_estimate_bytes = 100;
    CHECK(must_compile(heavy, tight, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_RESOURCE_OVER_BOUND && diag.status == EF_QUOTA);

    // Structural errors.
    Descriptor duplicate = base;
    duplicate.nodes.push_back(base.nodes[1]);
    CHECK(must_compile(duplicate, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_DUPLICATE_NODE);
    Descriptor dup_port = base;
    dup_port.nodes[1].ports.push_back(make_port("in", true, EF_DTYPE_FLOAT32, {1, 4}));
    CHECK(must_compile(dup_port, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_DUPLICATE_PORT);
    Descriptor missing_ref = base;
    missing_ref.edges[0].to_node = 99;
    CHECK(must_compile(missing_ref, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_MISSING_REFERENCE);
    Descriptor dup_edge = base;
    dup_edge.edges.push_back(base.edges[0]);
    CHECK(must_compile(dup_edge, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_DUPLICATE_EDGE);
    Descriptor unknown_op = base;
    unknown_op.nodes[1].op_name = "arbitrary_exec";
    CHECK(must_compile(unknown_op, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_UNSUPPORTED_OPERATION);
    Descriptor unknown_kind = base;
    unknown_kind.nodes[1].kind = static_cast<NodeKind>(99);
    CHECK(must_compile(unknown_kind, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_UNSUPPORTED_NODE_KIND);
    Descriptor type_mismatch = base;
    type_mismatch.nodes[1].ports[0] = make_port("in", true, EF_DTYPE_INT32, {1, 4});
    CHECK(must_compile(type_mismatch, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_TYPE_MISMATCH);
    Descriptor shape_mismatch = base;
    shape_mismatch.edges[0] = make_data_edge(1, "out", 2, "in");
    shape_mismatch.nodes[1].ports[0] = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
    shape_mismatch.nodes[1].ports[1] = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});
    CHECK(must_compile(shape_mismatch, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_TYPE_MISMATCH ||
          diag.code == EF_PIPELINE_DIAG_SHAPE_MISMATCH);
    Descriptor bad_output = base;
    bad_output.outputs[0].port_id = "missing";
    CHECK(must_compile(bad_output, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_OUTPUT_INVALID);
    Descriptor dup_output = base;
    dup_output.outputs.push_back(base.outputs[0]);
    CHECK(must_compile(dup_output, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_OUTPUT_INVALID);
    Descriptor oversized_meta = base;
    oversized_meta.metadata.assign(EF_PIPELINE_MAX_METADATA_BYTES + 1, 0);
    CHECK(must_compile(oversized_meta, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_OVERSIZED_GRAPH);

    // Self-cycle and multi-node cycle with witness.
    Descriptor self_cycle;
    self_cycle.pipeline_id = "unit.self-cycle";
    self_cycle.pipeline_version = 1;
    self_cycle.nodes = {make_op_node(1, "identity",
                                     make_port("in", true, EF_DTYPE_FLOAT32, {1}),
                                     make_port("out", false, EF_DTYPE_FLOAT32, {1}))};
    self_cycle.edges = {make_data_edge(1, "out", 1, "in")};
    self_cycle.outputs = {{1, "out"}};
    CHECK(must_compile(self_cycle, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_CYCLE);
    CHECK(diag.cycle_witness.find("1->1") != std::string::npos);

    Descriptor cycle;
    cycle.pipeline_id = "unit.cycle";
    cycle.pipeline_version = 1;
    const Port f32 = make_port("x", true, EF_DTYPE_FLOAT32, {1});
    const Port f32_out = make_port("y", false, EF_DTYPE_FLOAT32, {1});
    cycle.nodes = {make_op_node(1, "identity", f32, f32_out),
                   make_op_node(2, "identity", f32, f32_out)};
    cycle.edges = {make_data_edge(1, "y", 2, "x"), make_data_edge(2, "y", 1, "x")};
    cycle.outputs = {{2, "y"}};
    CHECK(must_compile(cycle, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_CYCLE);
    CHECK(diag.cycle_witness.find("->") != std::string::npos);

    Descriptor bad_condition = base;
    bad_condition.nodes.push_back(make_op_node(3, "identity", f32, f32_out));
    bad_condition.edges.push_back(make_condition_edge(2, "out", 3, Condition::True));
    bad_condition.outputs = {{2, "out"}};
    CHECK(must_compile(bad_condition, context, &diag) == nullptr);
    CHECK(diag.code == EF_PIPELINE_DIAG_INVALID_CONDITION);

    // Fuzzed malformed graphs reject safely (500 deterministic mutations).
    int accepted_bad = 0;
    for (int i = 0; i < 500; ++i) {
        Descriptor fuzzed = base;
        switch (i % 8) {
            case 0: fuzzed.nodes[1].node_id = fuzzed.nodes[0].node_id; break;
            case 1: fuzzed.nodes[1].op_name = "exec_" + std::to_string(i); break;
            case 2: fuzzed.edges.push_back(make_data_edge(2, "out", 1, "in")); break;
            case 3: fuzzed.edges[0].from_port = "n" + std::to_string(i); break;
            case 4: fuzzed.nodes[0].ports[0].is_input = false; break;
            case 5: fuzzed.nodes[1].resource_estimate_bytes = 1'000'000'000ull + i; break;
            case 6: fuzzed.nodes[0].model.manifest_digest = std::string(63, 'a'); break;
            default: fuzzed.schema_version = 2 + static_cast<uint32_t>(i % 5); break;
        }
        CompileContext fuzz_ctx = context;
        fuzz_ctx.resource_limit_bytes = 1000;
        CompileResult result = compile_pipeline(fuzzed, fuzz_ctx);
        if (result.status == EF_OK || result.plan != nullptr) accepted_bad++;
    }
    CHECK(accepted_bad == 0);
    std::printf("M6_METRIC fuzz_cases 500\n");
    std::printf("M6_METRIC fuzz_rejected 500\n");
    std::printf("M6_METRIC graph_digest %s\n", plan->digest.c_str());
    return 0;
}

int test_router_budget_clean() {
    ValueRouter router(8, 1);
    auto b1 = Buffer::copy_from("1234", 4);
    auto b2 = Buffer::copy_from("5678", 4);
    TensorSpec spec = make_spec(EF_DTYPE_FLOAT32, 1, (const uint64_t[]){1});
    std::string error;
    CHECK(router.publish(1, spec, b1, 0, false, &error) == EF_OK);
    CHECK(router.publish(2, spec, b2, 0, false, &error) == EF_QUOTA);
    CHECK(router.live_values() == 1 && router.live_bytes() == 4);
    router.release_all();
    CHECK(router.live_values() == 0 && router.live_bytes() == 0);
    return 0;
}

int test_chain_fanout_merge_and_replay() {
    // chain: scale_bias (x*2+1) -> scale_bias (x*-1+10)
    {
        const Port in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
        const Port out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});
        Descriptor descriptor;
        descriptor.pipeline_id = "unit.chain-ops";
        descriptor.pipeline_version = 1;
        descriptor.nodes = {make_op_node(1, "scale_bias", in, out, {2.0f, 1.0f}),
                            make_op_node(2, "scale_bias", in, out, {-1.0f, 10.0f})};
        descriptor.nodes[1].ports[0].port_id = "in";
        descriptor.nodes[1].ports[1].port_id = "out";
        descriptor.edges = {make_data_edge(1, "out", 2, "in")};
        descriptor.outputs = {{2, "out"}};
        auto plan = must_compile(descriptor, valid_context());
        CHECK(plan != nullptr);
        std::vector<std::string> traces;
        std::vector<std::string> digests;
        for (int run_idx = 0; run_idx < 2; ++run_idx) {
            auto scheduler = std::make_shared<FakeScheduler>(0x1111, true);
            RunOptions options = base_run_options(scheduler);
            add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
            PipelineRun run(*plan, options);
            std::string err;
            CHECK(run.validate(&err) == EF_OK);
            RunOutcome outcome = run.execute();
            CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
            CHECK(outcome.result_status == EF_OK);
            CHECK(outcome.outputs.size() == 1 && outcome.outputs[0] != nullptr);
            const auto* values = reinterpret_cast<const float*>(outcome.outputs[0]->data());
            CHECK(values[0] == 7.0f && values[1] == 5.0f);
            CHECK(outcome.node_statuses.size() == 2);
            CHECK(outcome.node_statuses[0].state == EF_PIPELINE_NODE_SUCCEEDED);
            CHECK(outcome.node_statuses[1].state == EF_PIPELINE_NODE_SUCCEEDED);
            CHECK(scheduler->submission_count() == 2);
            CHECK(outcome.node_work_total == 2 && outcome.node_work_on_scheduler == 2);
            CHECK(outcome.router_published == 2);
            CHECK(outcome.router_released_values == 2);
            CHECK(outcome.stale_callback_count == 0 && outcome.duplicate_completion_count == 0);
            traces.push_back(outcome.replay_trace_sha256);
            digests.push_back(outcome.output_digests[0]);
        }
        CHECK(traces[0] == traces[1]);
        CHECK(digests[0] == digests[1]);
        std::printf("M6_METRIC replay_trace_sha256 %s\n", traces[0].c_str());
        std::printf("M6_METRIC chain_output_sha256 %s\n", digests[0].c_str());
    }

    // fan-out + fan-in merge determinism under reordered completion order.
    {
        const Port f32_in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
        const Port f32_out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});
        Descriptor descriptor;
        descriptor.pipeline_id = "unit.fanout-merge";
        descriptor.pipeline_version = 1;
        Node root = make_op_node(1, "scale_bias", f32_in, f32_out, {1.0f, 0.0f});
        root.ports[0].port_id = "in";
        root.ports[1].port_id = "out";
        Node left = make_op_node(2, "scale_bias", f32_in, f32_out, {2.0f, 1.0f});
        left.ports[0].port_id = "in";
        left.ports[1].port_id = "out";
        Node right = make_op_node(3, "scale_bias", f32_in, f32_out, {3.0f, 2.0f});
        right.ports[0].port_id = "in";
        right.ports[1].port_id = "out";
        Node merge = make_agg_node(4,
                                   {make_port("l", true, EF_DTYPE_FLOAT32, {1, 2}),
                                    make_port("r", true, EF_DTYPE_FLOAT32, {1, 2})},
                                   make_port("out", false, EF_DTYPE_FLOAT32, {1, 2}),
                                   AggregationPolicy::RequireAll);
        descriptor.nodes = {root, left, right, merge};
        descriptor.edges = {make_data_edge(1, "out", 2, "in"),
                            make_data_edge(1, "out", 3, "in"),
                            make_data_edge(2, "out", 4, "l"),
                            make_data_edge(3, "out", 4, "r")};
        descriptor.outputs = {{4, "out"}};
        auto plan = must_compile(descriptor, valid_context());
        CHECK(plan != nullptr);
        double results[2][2] = {{0, 0}, {0, 0}};
        for (int order_idx = 0; order_idx < 2; ++order_idx) {
            auto scheduler = std::make_shared<FakeScheduler>(0x2222, true);
            // After root (handle1) completes, script left/right completion
            // order differently; handle assignment follows deterministic
            // submission order: root=1, then left=2, right=3.
            if (order_idx == 0) scheduler->set_script({1, 2, 3, 4});
            else scheduler->set_script({1, 3, 2, 4});
            RunOptions options = base_run_options(scheduler);
            add_input(&options, 1, "in", f32_in.spec, {1.0f, 2.0f});
            PipelineRun run(*plan, options);
            std::string err;
            CHECK(run.validate(&err) == EF_OK);
            RunOutcome outcome = run.execute();
            CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
            CHECK(outcome.outputs.size() == 1 && outcome.outputs[0] != nullptr);
            const auto* values = reinterpret_cast<const float*>(outcome.outputs[0]->data());
            // left = x*2+1; right = x*3+2; sum = x*5+3 => {8, 13}
            CHECK(values[0] == 8.0f && values[1] == 13.0f);
            results[order_idx][0] = values[0];
            results[order_idx][1] = values[1];
            CHECK(outcome.router_released_values == 4);
        }
        CHECK(results[0][0] == results[1][0] && results[0][1] == results[1][1]);
        std::printf("M6_METRIC fanout_merge_output_digest %s\n",
                    spec_digest(make_spec(EF_DTYPE_FLOAT32, 1, (const uint64_t[]){2})).c_str());
    }
    return 0;
}

int test_conditional_failure_policies() {
    const Port cond_in = make_port("cond", true, EF_DTYPE_INT32, {1});
    const Port cond_out = make_port("cond", false, EF_DTYPE_INT32, {1});
    const Port f32_in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
    const Port f32_out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});
    Descriptor cond_desc;
    cond_desc.pipeline_id = "unit.conditional";
    cond_desc.pipeline_version = 1;
    Node cond_node = make_op_node(1, "identity", cond_in, cond_out);
    cond_node.ports[0].port_id = "cond";
    cond_node.ports[1].port_id = "cond_out";
    Node branch_true = make_op_node(2, "identity", f32_in, f32_out);
    branch_true.ports[0].port_id = "in";
    branch_true.ports[1].port_id = "out";
    Node branch_false = make_op_node(3, "identity", f32_in, f32_out);
    branch_false.ports[0].port_id = "in";
    branch_false.ports[1].port_id = "out";
    Node merge = make_agg_node(4,
                               {make_port("a", true, EF_DTYPE_FLOAT32, {1, 2}),
                                make_port("b", true, EF_DTYPE_FLOAT32, {1, 2})},
                               make_port("out", false, EF_DTYPE_FLOAT32, {1, 2}),
                               AggregationPolicy::AllowSkipped);
    cond_desc.nodes = {cond_node, branch_true, branch_false, merge};
    cond_desc.edges = {make_condition_edge(1, "cond_out", 2, Condition::True),
                       make_condition_edge(1, "cond_out", 3, Condition::False),
                       make_data_edge(2, "out", 4, "a"),
                       make_data_edge(3, "out", 4, "b")};
    cond_desc.outputs = {{4, "out"}};
    auto plan = must_compile(cond_desc, valid_context());
    CHECK(plan != nullptr);
    for (int cond = 0; cond <= 1; ++cond) {
        auto scheduler = std::make_shared<FakeScheduler>(0x3333, true);
        RunOptions options = base_run_options(scheduler);
        add_int_input(&options, 1, "cond", cond_in.spec, cond);
        add_input(&options, 2, "in", f32_in.spec, {3.0f, 4.0f});
        add_input(&options, 3, "in", f32_in.spec, {9.0f, 8.0f});
        PipelineRun run(*plan, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
        CHECK(outcome.outputs.size() == 1 && outcome.outputs[0] != nullptr);
        const auto* values = reinterpret_cast<const float*>(outcome.outputs[0]->data());
        if (cond == 1) {
            CHECK(values[0] == 3.0f && values[1] == 4.0f);
            // node 2 (true branch) succeeded, node 3 skipped condition_not_selected
            bool saw_skip = false;
            for (const auto& status : outcome.node_statuses) {
                if (status.node_id == 3) {
                    CHECK(status.state == EF_PIPELINE_NODE_SKIPPED);
                    saw_skip = true;
                }
            }
            CHECK(saw_skip);
        } else {
            CHECK(values[0] == 9.0f && values[1] == 8.0f);
            bool saw_skip = false;
            for (const auto& status : outcome.node_statuses) {
                if (status.node_id == 2) {
                    CHECK(status.state == EF_PIPELINE_NODE_SKIPPED);
                    saw_skip = true;
                }
            }
            CHECK(saw_skip);
        }
    }

    // All branches skipped: only output node is conditionally skipped.
    {
        Descriptor skip_desc;
        skip_desc.pipeline_id = "unit.all-skipped";
        skip_desc.pipeline_version = 1;
        Node c = make_op_node(1, "identity", cond_in, cond_out);
        c.ports[0].port_id = "cond";
        c.ports[1].port_id = "cond_out";
        Node branch = make_op_node(2, "identity", f32_in, f32_out);
        branch.ports[0].port_id = "in";
        branch.ports[1].port_id = "out";
        skip_desc.nodes = {c, branch};
        skip_desc.edges = {make_condition_edge(1, "cond_out", 2, Condition::True)};
        skip_desc.outputs = {{2, "out"}};
        auto skip_plan = must_compile(skip_desc, valid_context());
        CHECK(skip_plan != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x3333, true);
        RunOptions options = base_run_options(scheduler);
        add_int_input(&options, 1, "cond", cond_in.spec, 0);
        add_input(&options, 2, "in", f32_in.spec, {1.0f, 2.0f});
        PipelineRun run(*skip_plan, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_SKIPPED);
        CHECK(outcome.outputs.size() == 1 && outcome.outputs[0] == nullptr);
    }

    // Predicate type error (INT32 metadata value must be 0 or 1).
    {
        auto scheduler = std::make_shared<FakeScheduler>(0x3333, true);
        RunOptions options = base_run_options(scheduler);
        add_int_input(&options, 1, "cond", cond_in.spec, 2);
        add_input(&options, 2, "in", f32_in.spec, {3.0f, 4.0f});
        add_input(&options, 3, "in", f32_in.spec, {9.0f, 8.0f});
        PipelineRun run(*plan, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_FAILED);
        CHECK(outcome.result_status == EF_INVALID_ARGUMENT);
        bool found = false;
        for (const auto& status : outcome.node_statuses) {
            if (status.node_id == 2) {
                CHECK(status.state == EF_PIPELINE_NODE_FAILED);
                CHECK(std::string(status.reason) == "predicate_type_error");
                found = true;
            }
        }
        CHECK(found);
        CHECK(outcome.outputs[0] == nullptr);
    }

    auto make_parallel_models = [&](FailurePolicy failed_policy, const std::string& failed_model) {
        Descriptor d;
        d.pipeline_id = "unit.parallel-failure";
        d.pipeline_version = 1;
        d.failure_policy = FailurePolicy::FailFast;
        Node a = make_model_node(1, failed_model, f32_in, f32_out, failed_policy);
        a.ports[0].port_id = "in";
        a.ports[1].port_id = "out";
        Node a_dep = make_op_node(2, "scale_bias", f32_in, f32_out, {1.0f, 0.0f});
        a_dep.ports[0].port_id = "in";
        a_dep.ports[1].port_id = "out";
        Node b = make_model_node(3, "good-model", f32_in, f32_out, failed_policy);
        b.ports[0].port_id = "in";
        b.ports[1].port_id = "out";
        Node b_dep = make_op_node(4, "scale_bias", f32_in, f32_out, {1.0f, 0.0f});
        b_dep.ports[0].port_id = "in";
        b_dep.ports[1].port_id = "out";
        d.nodes = {a, a_dep, b, b_dep};
        d.edges = {make_data_edge(1, "out", 2, "in"), make_data_edge(3, "out", 4, "in")};
        d.outputs = {{2, "out"}, {4, "out"}};
        return d;
    };
    auto model_executor = std::make_shared<FakeModelExecutor>();

    // Fail-fast: failure cancels independent active/queued work and skips pending.
    {
        Descriptor d = make_parallel_models(FailurePolicy::FailFast, "bad-model");
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x4444, true);
        // script: task1 (bad model) runs first and fails; task2 (good model) queued.
        scheduler->set_script({1, 2, 3, 4});
        RunOptions options = base_run_options(scheduler);
        options.model_executor = model_executor;
        add_input(&options, 1, "in", f32_in.spec, {1.0f, 2.0f});
        add_input(&options, 3, "in", f32_in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_FAILED);
        CHECK(outcome.result_status == EF_RUNTIME_ERROR);
        CHECK(scheduler->cancel_call_count() >= 1);
        for (const auto& status : outcome.node_statuses) {
            if (status.node_id == 1) CHECK(status.state == EF_PIPELINE_NODE_FAILED);
            if (status.node_id == 2) {
                CHECK(status.state == EF_PIPELINE_NODE_SKIPPED);
                CHECK(std::string(status.reason) == "fail_fast");
            }
        }
        // No automatic retry: each node submitted at most once.
        auto subs = scheduler->submissions();
        std::map<std::string, int> counts;
        for (const auto& s : subs) counts[s]++;
        for (const auto& entry : counts) CHECK(entry.second == 1);
    }

    // Allow independent: independent branch finishes; run still FAILED; no outputs.
    {
        Descriptor d = make_parallel_models(FailurePolicy::AllowIndependent, "bad-model");
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x4444, true);
        scheduler->set_script({2, 1, 3, 4});
        RunOptions options = base_run_options(scheduler);
        options.model_executor = model_executor;
        add_input(&options, 1, "in", f32_in.spec, {1.0f, 2.0f});
        add_input(&options, 3, "in", f32_in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_FAILED);
        bool branch_b_done = false;
        bool dep_a_skipped = false;
        for (const auto& status : outcome.node_statuses) {
            if (status.node_id == 4) branch_b_done = status.state == EF_PIPELINE_NODE_SUCCEEDED;
            if (status.node_id == 2) {
                dep_a_skipped = status.state == EF_PIPELINE_NODE_SKIPPED &&
                                std::string(status.reason) == "upstream_failed";
            }
        }
        CHECK(branch_b_done && dep_a_skipped);
        CHECK(outcome.outputs[0] == nullptr && outcome.outputs[1] == nullptr);
    }

    // Tolerate: failed branch tolerated -> PARTIAL_SUCCESS with independent output.
    {
        Descriptor d = make_parallel_models(FailurePolicy::Tolerate, "bad-model");
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x4444, true);
        RunOptions options = base_run_options(scheduler);
        options.model_executor = model_executor;
        add_input(&options, 1, "in", f32_in.spec, {1.0f, 2.0f});
        add_input(&options, 3, "in", f32_in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_PARTIAL_SUCCESS);
        CHECK(outcome.result_status == EF_OK);
        CHECK(outcome.outputs[0] == nullptr);
        CHECK(outcome.outputs[1] != nullptr);
        const auto* values = reinterpret_cast<const float*>(outcome.outputs[1]->data());
        CHECK(values[0] == 11.0f && values[1] == 12.0f);
    }

    // Selected conditional branch fails: merge is skipped/upstream_failed and
    // run reports FAILED, never partial success with an empty result.
    {
        Descriptor d;
        d.pipeline_id = "unit.conditional-failure";
        d.pipeline_version = 1;
        Node c = make_op_node(1, "identity", cond_in, cond_out);
        c.ports[0].port_id = "cond";
        c.ports[1].port_id = "cond_out";
        Node true_branch = make_model_node(2, "bad-model", f32_in, f32_out,
                                           FailurePolicy::Tolerate);
        true_branch.ports[0].port_id = "in";
        true_branch.ports[1].port_id = "out";
        Node false_branch = make_op_node(3, "identity", f32_in, f32_out, {}, FailurePolicy::Tolerate);
        false_branch.ports[0].port_id = "in";
        false_branch.ports[1].port_id = "out";
        Node merge2 = make_agg_node(4,
                                    {make_port("a", true, EF_DTYPE_FLOAT32, {1, 2}),
                                     make_port("b", true, EF_DTYPE_FLOAT32, {1, 2})},
                                    make_port("out", false, EF_DTYPE_FLOAT32, {1, 2}),
                                    AggregationPolicy::AllowSkipped, FailurePolicy::Tolerate);
        d.nodes = {c, true_branch, false_branch, merge2};
        d.edges = {make_condition_edge(1, "cond_out", 2, Condition::True),
                   make_condition_edge(1, "cond_out", 3, Condition::False),
                   make_data_edge(2, "out", 4, "a"),
                   make_data_edge(3, "out", 4, "b")};
        d.outputs = {{4, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x4444, true);
        RunOptions options = base_run_options(scheduler);
        options.model_executor = model_executor;
        add_int_input(&options, 1, "cond", cond_in.spec, 1);
        add_input(&options, 2, "in", f32_in.spec, {3.0f, 4.0f});
        add_input(&options, 3, "in", f32_in.spec, {9.0f, 8.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_FAILED);
        CHECK(outcome.outputs[0] == nullptr);
        bool merge_skipped = false;
        for (const auto& status : outcome.node_statuses) {
            if (status.node_id == 4) {
                CHECK(status.state == EF_PIPELINE_NODE_SKIPPED);
                CHECK(std::string(status.reason) == "upstream_failed");
                merge_skipped = true;
            }
        }
        CHECK(merge_skipped);
    }
    return 0;
}

int test_cancellation_deadline_rejection_and_callbacks() {
    const Port in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
    const Port out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});

    // Pre-expired run deadline: no task submitted.
    {
        Descriptor d;
        d.pipeline_id = "unit.deadline";
        d.pipeline_version = 1;
        d.nodes = {make_op_node(1, "identity", in, out)};
        d.outputs = {{1, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x5555, true);
        RunOptions options = base_run_options(scheduler);
        options.deadline_offset_ns = 1;
        add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_DEADLINE_EXCEEDED);
        CHECK(outcome.result_status == EF_TIMEOUT);
        CHECK(scheduler->submission_count() == 0);
        CHECK(outcome.node_statuses[0].state == EF_PIPELINE_NODE_SKIPPED);
    }

    // Cancellation while a task is running with unsupported native cancel:
    // queued task cancelled immediately; running task stays pending until
    // completion; output discarded; run terminates CANCELLED.
    {
        Descriptor d;
        d.pipeline_id = "unit.cancel";
        d.pipeline_version = 1;
        d.nodes = {make_op_node(1, "identity", in, out), make_op_node(3, "identity", in, out)};
        d.outputs = {{1, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x5555, false);
        RunOptions options = base_run_options(scheduler);
        options.max_inflight_nodes = 2;
        add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
        add_input(&options, 3, "in", in.spec, {3.0f, 4.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome;
        std::thread runner([&]() { outcome = run.execute(); });
        CHECK(scheduler->wait_for_submissions(2));
        const auto handles = scheduler->handles();
        CHECK(handles.size() == 2);
        scheduler->begin(handles[0]);
        run.request_cancel();
        CHECK(scheduler->wait_for_cancel_requested(handles[0]));
        scheduler->finish(handles[0], true, EF_CANCELLED);
        runner.join();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_CANCELLED);
        CHECK(outcome.result_status == EF_CANCELLED);
        CHECK(outcome.outputs[0] == nullptr);
        int cancelled_nodes = 0;
        for (const auto& status : outcome.node_statuses) {
            if (status.state == EF_PIPELINE_NODE_CANCELLED) cancelled_nodes++;
        }
        CHECK(cancelled_nodes >= 1);
        CHECK(scheduler->cancel_call_count() >= 1);
    }

    // Run deadline fires during active work; pending cancellation until worker
    // boundary; run ends DEADLINE_EXCEEDED.
    {
        Descriptor d;
        d.pipeline_id = "unit.deadline-active";
        d.pipeline_version = 1;
        d.nodes = {make_op_node(1, "identity", in, out)};
        d.outputs = {{1, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x5555, false);
        RunOptions options = base_run_options(scheduler);
        options.deadline_offset_ns = 5'000'000ull; // 5 ms
        add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome;
        std::thread runner([&]() { outcome = run.execute(); });
        CHECK(scheduler->wait_for_submissions(1));
        const auto handles = scheduler->handles();
        scheduler->begin(handles[0]);
        CHECK(scheduler->wait_for_cancel_requested(handles[0], 2000));
        scheduler->finish(handles[0], true, EF_TIMEOUT);
        runner.join();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_DEADLINE_EXCEEDED);
        CHECK(outcome.result_status == EF_TIMEOUT);
        CHECK(outcome.outputs[0] == nullptr);
    }

    // Scheduler rejection: explicit node failure and propagated skip, no hang.
    {
        Descriptor d;
        d.pipeline_id = "unit.reject";
        d.pipeline_version = 1;
        d.failure_policy = FailurePolicy::AllowIndependent;
        d.nodes = {make_op_node(1, "identity", in, out),
                   make_op_node(2, "identity", in, out)};
        d.edges = {make_data_edge(1, "out", 2, "in")};
        d.outputs = {{2, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x5555, true);
        scheduler->reject_next_ = 1;
        RunOptions options = base_run_options(scheduler);
        add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_FAILED);
        CHECK(outcome.result_status == EF_QUOTA);
        bool node1_failed = false, node2_skipped = false;
        for (const auto& status : outcome.node_statuses) {
            if (status.node_id == 1) {
                node1_failed = status.state == EF_PIPELINE_NODE_FAILED &&
                               std::string(status.reason).find("scheduler_rejected") !=
                                   std::string::npos;
            }
            if (status.node_id == 2) {
                node2_skipped = status.state == EF_PIPELINE_NODE_SKIPPED &&
                                std::string(status.reason) == "upstream_failed";
            }
        }
        CHECK(node1_failed && node2_skipped);
    }

    // Duplicate completion callbacks are ignored safely.
    {
        Descriptor d;
        d.pipeline_id = "unit.duplicate";
        d.pipeline_version = 1;
        d.nodes = {make_op_node(1, "identity", in, out)};
        d.outputs = {{1, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x5555, true);
        scheduler->duplicate_next_completion_ = true;
        RunOptions options = base_run_options(scheduler);
        add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
        CHECK(outcome.duplicate_completion_count == 1);
        CHECK(outcome.node_statuses[0].state == EF_PIPELINE_NODE_SUCCEEDED);
    }

    // Bounded in-flight nodes: no more than max_inflight submitted at once.
    {
        Descriptor d;
        d.pipeline_id = "unit.bounded";
        d.pipeline_version = 1;
        for (uint32_t i = 1; i <= 4; ++i) d.nodes.push_back(make_op_node(i, "identity", in, out));
        d.outputs = {{1, "out"}};
        auto p = must_compile(d, valid_context());
        CHECK(p != nullptr);
        auto scheduler = std::make_shared<FakeScheduler>(0x5555, true);
        RunOptions options = base_run_options(scheduler);
        options.max_inflight_nodes = 2;
        for (uint32_t i = 1; i <= 4; ++i) {
            add_input(&options, i, "in", in.spec, {1.0f, 2.0f});
        }
        PipelineRun run(*p, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
        CHECK(scheduler->submission_count() == 4);
        CHECK(scheduler->max_outstanding() <= 2);
        CHECK(outcome.node_work_total == 4);
    }
    return 0;
}

int test_real_m5_execution_and_negative_controls() {
    // Real M5 scheduler execution: all node work runs on an M5 worker thread,
    // not on the graph coordinator caller thread; no graph threads exist.
    {
        const Port in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
        const Port out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});
        Descriptor d;
        d.pipeline_id = "unit.real-m5";
        d.pipeline_version = 1;
        d.nodes = {make_op_node(1, "scale_bias", in, out, {2.0f, 1.0f}),
                   make_op_node(2, "scale_bias", in, out, {1.0f, 0.0f})};
        d.nodes[1].ports[0].port_id = "in";
        d.nodes[1].ports[1].port_id = "out";
        d.edges = {make_data_edge(1, "out", 2, "in")};
        d.outputs = {{2, "out"}};
        auto plan = must_compile(d, valid_context());
        CHECK(plan != nullptr);
        edgeflow::scheduler::Scheduler::InternalConfig m5_config;
        m5_config.policy.queue_capacity[0] = 4;
        m5_config.policy.queue_capacity[1] = 4;
        m5_config.policy.queue_capacity[2] = 4;
        m5_config.worker_count = 1;
        std::shared_ptr<edgeflow::scheduler::Scheduler> m5;
        std::string error;
        CHECK(edgeflow::scheduler::Scheduler::create(m5_config, &m5, &error) == EF_OK);
        auto adapter = std::make_shared<M5PipelineScheduler>(m5);
        RunOptions options = base_run_options(adapter);
        add_input(&options, 1, "in", in.spec, {3.0f, 4.0f});
        PipelineRun run(*plan, options);
        std::string err;
        CHECK(run.validate(&err) == EF_OK);
        RunOutcome outcome = run.execute();
        CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
        const auto* values = reinterpret_cast<const float*>(outcome.outputs[0]->data());
        CHECK(values[0] == 7.0f && values[1] == 9.0f);
        CHECK(outcome.node_work_total == 2);
        CHECK(outcome.node_work_on_scheduler == 2);
        CHECK(outcome.work_thread_ids.size() == 2);
        CHECK(outcome.work_thread_ids[0] != outcome.coordinator_thread_id);
        CHECK(outcome.work_thread_ids[0] == outcome.work_thread_ids[1]);
        for (const auto& event : outcome.trace) {
            if (event.kind == "submit" || event.kind == "complete") {
                CHECK(event.scheduler_id == adapter->scheduler_id());
            }
        }
        m5->shutdown();
    }

    // Negative controls: inject cycle bypass, early release and second
    // scheduler; invariant checkers must detect each.
    const Port in = make_port("in", true, EF_DTYPE_FLOAT32, {1, 2});
    const Port out = make_port("out", false, EF_DTYPE_FLOAT32, {1, 2});
    Descriptor d;
    d.pipeline_id = "unit.negative";
    d.pipeline_version = 1;
    d.nodes = {make_op_node(1, "identity", in, out), make_op_node(2, "identity", in, out)};
    d.nodes[1].ports[0].port_id = "in";
    d.nodes[1].ports[1].port_id = "out";
    d.edges = {make_data_edge(1, "out", 2, "in")};
    d.outputs = {{2, "out"}};
    auto plan = must_compile(d, valid_context());
    CHECK(plan != nullptr);
    CHECK(plan_acyclic(*plan));
    CompiledPlan bypassed = *plan;
    PlanEdge cycle_edge;
    cycle_edge.from_node_index = 1;
    cycle_edge.to_node_index = 0;
    cycle_edge.from_node = 2;
    cycle_edge.to_node = 1;
    cycle_edge.kind = EdgeKind::Data;
    cycle_edge.edge_index = bypassed.edges.size();
    bypassed.edges.push_back(cycle_edge);
    CHECK(!plan_acyclic(bypassed));
    std::printf("M6_NEGATIVE_CONTROL cycle_bypass DETECTED\n");

    // Valid router simulation: publish 2 consumers, two releases, take.
    std::vector<RouterSimEvent> valid_events = {
        {"publish", 1, 0, 2}, {"use", 1, 0, 0}, {"release", 1, 1, 0},
        {"use", 1, 0, 0}, {"release", 1, 0, 0}, {"take", 1, 0, 0}};
    CHECK(router_sim_invariants_ok(valid_events));
    std::vector<RouterSimEvent> early_release = valid_events;
    early_release[0].consumer_count = 1; // wrong consumer count frees early
    CHECK(!router_sim_invariants_ok(early_release));
    std::printf("M6_NEGATIVE_CONTROL early_release DETECTED\n");

    auto scheduler = std::make_shared<FakeScheduler>(0x7777, true);
    RunOptions options = base_run_options(scheduler);
    add_input(&options, 1, "in", in.spec, {1.0f, 2.0f});
    PipelineRun run(*plan, options);
    std::string err;
    CHECK(run.validate(&err) == EF_OK);
    RunOutcome outcome = run.execute();
    CHECK(outcome.run_status == EF_PIPELINE_RUN_COMPLETED);
    auto check_single_scheduler = [&](const std::vector<TraceEvent>& trace, uint64_t expected) {
        for (const auto& event : trace) {
            if ((event.kind == "submit" || event.kind == "complete") &&
                event.scheduler_id != expected) {
                return false;
            }
        }
        return true;
    };
    CHECK(check_single_scheduler(outcome.trace, scheduler->scheduler_id()));
    auto second_scheduler_trace = outcome.trace;
    for (auto& event : second_scheduler_trace) {
        if (event.kind == "submit") {
            event.scheduler_id = scheduler->scheduler_id() + 1;
            break;
        }
    }
    CHECK(!check_single_scheduler(second_scheduler_trace, scheduler->scheduler_id()));
    std::printf("M6_NEGATIVE_CONTROL second_scheduler DETECTED\n");
    return 0;
}

}  // namespace

int main() {
    if (test_schema_compile_digest_and_fuzz() != 0) return 1;
    if (test_router_budget_clean() != 0) return 1;
    if (test_chain_fanout_merge_and_replay() != 0) return 1;
    if (test_conditional_failure_policies() != 0) return 1;
    if (test_cancellation_deadline_rejection_and_callbacks() != 0) return 1;
    if (test_real_m5_execution_and_negative_controls() != 0) return 1;
    std::printf("M6 pipeline unit OK\n");
    return 0;
}
