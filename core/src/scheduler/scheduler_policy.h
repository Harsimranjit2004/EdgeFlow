#pragma once

#include <edgeflow/ef_scheduler.h>

#include <cstdint>
#include <string>
#include <vector>

namespace edgeflow::scheduler {

enum class TaskClass : int32_t {
    Background = EF_TASK_CLASS_BACKGROUND,
    Interactive = EF_TASK_CLASS_INTERACTIVE,
    System = EF_TASK_CLASS_SYSTEM,
};

enum class PolicyMode : int32_t {
    Strict = EF_TASK_POLICY_STRICT,
    BestEffort = EF_TASK_POLICY_BEST_EFFORT,
};

enum class Outcome : int32_t {
    Admit = EF_SCHEDULER_OUTCOME_ADMIT,
    Queue = EF_SCHEDULER_OUTCOME_QUEUE,
    Defer = EF_SCHEDULER_OUTCOME_DEFER,
    Cancel = EF_SCHEDULER_OUTCOME_CANCEL,
    Reject = EF_SCHEDULER_OUTCOME_REJECT,
    Adjust = EF_SCHEDULER_OUTCOME_ADJUST,
};

enum class Reason : int32_t {
    None = EF_SCHEDULER_REASON_NONE,
    InvalidDescriptor = EF_SCHEDULER_REASON_INVALID_DESCRIPTOR,
    DeadlineExpired = EF_SCHEDULER_REASON_DEADLINE_EXPIRED,
    DeadlineInfeasible = EF_SCHEDULER_REASON_DEADLINE_INFEASIBLE,
    EstimateUnknown = EF_SCHEDULER_REASON_ESTIMATE_UNKNOWN,
    QueueFull = EF_SCHEDULER_REASON_QUEUE_FULL,
    ClassCap = EF_SCHEDULER_REASON_CLASS_CAP,
    Oversize = EF_SCHEDULER_REASON_OVERSIZE,
    BudgetExhausted = EF_SCHEDULER_REASON_BUDGET_EXHAUSTED,
    ResourceUnavailable = EF_SCHEDULER_REASON_RESOURCE_UNAVAILABLE,
    CancelledRequest = EF_SCHEDULER_REASON_CANCELLED_REQUEST,
    PolicyRejected = EF_SCHEDULER_REASON_POLICY_REJECTED,
    ShuttingDown = EF_SCHEDULER_REASON_SHUTTING_DOWN,
};

struct PolicyConfig {
    uint32_t worker_count = 1;
    uint32_t queue_capacity[3] = {16, 16, 16};
    uint64_t aging_interval_ns = 10'000'000; // 10 ms
    uint32_t aging_boost_per_interval = 1;
    uint32_t estimate_confidence_min = 50;
    uint32_t policy_version = EF_SCHEDULER_POLICY_VERSION;
};

struct TaskInput {
    std::string request_id;
    TaskClass task_class = TaskClass::Interactive;
    int32_t priority = 0;
    uint64_t now_ns = 0;
    uint64_t deadline_offset_ns = 0; // 0 = none
    uint64_t service_estimate_ns = 0;
    uint32_t estimate_confidence = 0;
    uint64_t resource_bytes = 0;
    PolicyMode mode = PolicyMode::Strict;
    uint32_t flags = 0;
    uint64_t telemetry_run_id = 0;
    uint64_t telemetry_trace_id = 0;
    uint64_t telemetry_parent_span_id = 0;
    uint64_t telemetry_node_id = 0;
};

struct AdmissionSnapshot {
    uint64_t now_ns = 0;
    uint32_t running = 0;
    uint32_t queued[3] = {0, 0, 0};
    uint64_t queue_wait_ns = 0;
    bool has_resource_governor = false;
    uint64_t budget_effective = 0;
    uint64_t budget_accounted = 0; // committed + pending
};

struct AdmissionDecision {
    Outcome outcome = Outcome::Reject;
    Reason reason = Reason::None;
    uint64_t deadline_abs_ns = 0;
    bool estimate_known = false;
    std::string detail;
    std::vector<std::string> suggested_victims;
};

// Class bands guarantee higher classes never rank below lower ones:
// BACKGROUND base 0, INTERACTIVE base 100, SYSTEM base 200; base+63 is the
// class priority ceiling. Any priority in 0..31 plus capped aging stays in band.
constexpr int32_t kClassBase[3] = {0, 100, 200};
constexpr int32_t kClassCap = 63;
constexpr int32_t kMinPriority = 0;
constexpr int32_t kMaxPriority = 31;

int class_index(TaskClass task_class);
int32_t effective_priority(
    TaskClass task_class,
    int32_t base_priority,
    uint64_t enqueue_ns,
    uint64_t now_ns,
    const PolicyConfig& config);
bool estimate_known(const TaskInput& input, const PolicyConfig& config);
AdmissionDecision evaluate_admission(
    const TaskInput& input,
    const AdmissionSnapshot& snapshot,
    const PolicyConfig& config);
ef_status_t status_for_reason(Reason reason);
const char* reason_name(Reason reason);

}  // namespace edgeflow::scheduler
