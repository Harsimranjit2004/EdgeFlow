#include "scheduler/scheduler_policy.h"

#include <algorithm>
#include <limits>
#include <sstream>

namespace edgeflow::scheduler {
namespace {

uint64_t saturating_add(uint64_t left, uint64_t right) {
    if (left > std::numeric_limits<uint64_t>::max() - right) {
        return std::numeric_limits<uint64_t>::max();
    }
    return left + right;
}

bool valid_request_id(const std::string& id) {
    if (id.size() > EF_SCHEDULER_REQUEST_ID_MAX) return false;
    for (unsigned char c : id) {
        if (c < 0x20 || c >= 0x7f) return false;
    }
    return true;
}

}  // namespace

int class_index(TaskClass task_class) {
    switch (task_class) {
        case TaskClass::Background: return 0;
        case TaskClass::Interactive: return 1;
        case TaskClass::System: return 2;
        default: return -1;
    }
}

int32_t effective_priority(
    TaskClass task_class,
    int32_t base_priority,
    uint64_t enqueue_ns,
    uint64_t now_ns,
    const PolicyConfig& config) {
    const int index = class_index(task_class);
    if (index < 0) return 0;
    const uint64_t elapsed = now_ns > enqueue_ns ? now_ns - enqueue_ns : 0;
    const uint64_t intervals =
        config.aging_interval_ns == 0 ? 0 : elapsed / config.aging_interval_ns;
    const uint64_t raw_boost = intervals * config.aging_boost_per_interval;
    const int32_t room = kClassCap - base_priority;
    const int32_t boost = static_cast<int32_t>(
        std::min<uint64_t>(raw_boost, static_cast<uint64_t>(room > 0 ? room : 0)));
    return kClassBase[index] + base_priority + boost;
}

bool estimate_known(const TaskInput& input, const PolicyConfig& config) {
    return input.service_estimate_ns > 0 &&
           input.estimate_confidence >= config.estimate_confidence_min;
}

ef_status_t status_for_reason(Reason reason) {
    switch (reason) {
        case Reason::None: return EF_OK;
        case Reason::InvalidDescriptor: return EF_INVALID_ARGUMENT;
        case Reason::DeadlineExpired:
        case Reason::DeadlineInfeasible: return EF_TIMEOUT;
        case Reason::EstimateUnknown:
        case Reason::ResourceUnavailable: return EF_NOT_SUPPORTED;
        case Reason::QueueFull:
        case Reason::ClassCap:
        case Reason::Oversize:
        case Reason::BudgetExhausted: return EF_QUOTA;
        case Reason::CancelledRequest: return EF_CANCELLED;
        case Reason::PolicyRejected: return EF_NOT_SUPPORTED;
        case Reason::ShuttingDown: return EF_INVALID_STATE;
        default: return EF_NOT_SUPPORTED;
    }
}

const char* reason_name(Reason reason) {
    switch (reason) {
        case Reason::None: return "ok";
        case Reason::InvalidDescriptor: return "invalid_descriptor";
        case Reason::DeadlineExpired: return "deadline_expired";
        case Reason::DeadlineInfeasible: return "deadline_infeasible";
        case Reason::EstimateUnknown: return "estimate_unknown";
        case Reason::QueueFull: return "queue_full";
        case Reason::ClassCap: return "class_cap";
        case Reason::Oversize: return "oversize";
        case Reason::BudgetExhausted: return "budget_exhausted";
        case Reason::ResourceUnavailable: return "resource_unavailable";
        case Reason::CancelledRequest: return "cancelled_request";
        case Reason::PolicyRejected: return "policy_rejected";
        case Reason::ShuttingDown: return "shutting_down";
        default: return "unknown";
    }
}

AdmissionDecision evaluate_admission(
    const TaskInput& input,
    const AdmissionSnapshot& snapshot,
    const PolicyConfig& config) {
    AdmissionDecision decision;
    const int index = class_index(input.task_class);
    if (index < 0 || input.priority < kMinPriority || input.priority > kMaxPriority ||
        input.estimate_confidence > 100 ||
        (input.flags & ~EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE) != 0 ||
        !valid_request_id(input.request_id) ||
        (input.mode != PolicyMode::Strict && input.mode != PolicyMode::BestEffort)) {
        decision.outcome = Outcome::Reject;
        decision.reason = Reason::InvalidDescriptor;
        decision.detail = "invalid task descriptor";
        return decision;
    }
    if (config.policy_version != EF_SCHEDULER_POLICY_VERSION) {
        decision.outcome = Outcome::Reject;
        decision.reason = Reason::PolicyRejected;
        decision.detail = "unknown scheduler policy version";
        return decision;
    }
    if (input.deadline_offset_ns > 0) {
        decision.deadline_abs_ns =
            (input.flags & EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE) != 0
                ? input.deadline_offset_ns
                : saturating_add(input.now_ns, input.deadline_offset_ns);
    }
    // 1. Already-expired work never starts or occupies queue capacity.
    if (decision.deadline_abs_ns != 0 && input.now_ns >= decision.deadline_abs_ns) {
        decision.outcome = Outcome::Reject;
        decision.reason = Reason::DeadlineExpired;
        decision.detail = "deadline already expired at submission";
        return decision;
    }
    decision.estimate_known = estimate_known(input, config);
    // 2. Strict policy never admits/admit-uncertain service estimates.
    if (input.mode == PolicyMode::Strict && !decision.estimate_known) {
        decision.outcome = Outcome::Reject;
        decision.reason = Reason::EstimateUnknown;
        decision.detail = "strict policy requires a known service estimate with sufficient confidence";
        return decision;
    }
    // 3. Deadline feasibility uses the conservative service estimate + queue wait.
    if (decision.deadline_abs_ns != 0 && decision.estimate_known) {
        const uint64_t remaining = decision.deadline_abs_ns - input.now_ns;
        const uint64_t required = saturating_add(input.service_estimate_ns, snapshot.queue_wait_ns);
        if (required > remaining) {
            decision.outcome = Outcome::Reject;
            decision.reason = Reason::DeadlineInfeasible;
            decision.detail = "conservative service estimate plus queue wait exceeds deadline";
            return decision;
        }
    }
    // 4. Resource/oversize checks against M4 accounting budget (estimates only).
    if (input.resource_bytes > 0) {
        if (!snapshot.has_resource_governor) {
            decision.outcome = Outcome::Reject;
            decision.reason = Reason::ResourceUnavailable;
            decision.detail = "task requests resource_bytes without an M4 resource governor";
            return decision;
        }
        if (input.resource_bytes > snapshot.budget_effective) {
            decision.outcome = Outcome::Reject;
            decision.reason = Reason::Oversize;
            decision.detail = "resource request exceeds effective accounting budget";
            return decision;
        }
        const uint64_t accounted = snapshot.budget_accounted;
        if (accounted > snapshot.budget_effective ||
            input.resource_bytes > snapshot.budget_effective - accounted) {
            decision.outcome = Outcome::Reject;
            decision.reason = Reason::BudgetExhausted;
            decision.detail = "accounted budget cannot satisfy task resource request";
            return decision;
        }
    }
    // 5. Bounded per-class queue capacity.
    const uint32_t capacity = config.queue_capacity[index];
    if (snapshot.queued[index] >= capacity) {
        decision.outcome = Outcome::Reject;
        decision.reason = Reason::QueueFull;
        decision.detail = "per-class queue capacity reached";
        return decision;
    }
    // 6. Best-effort with unknown estimate may queue with explicit ESTIMATE_UNKNOWN.
    if (input.mode == PolicyMode::BestEffort && !decision.estimate_known) {
        decision.outcome = Outcome::Queue;
        decision.reason = Reason::EstimateUnknown;
        decision.detail = "best-effort queued with unknown service estimate";
        return decision;
    }
    decision.outcome = Outcome::Admit;
    decision.reason = Reason::None;
    decision.detail = "admitted";
    return decision;
}

}  // namespace edgeflow::scheduler
