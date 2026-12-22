#include "scheduler/scheduler.h"

#include "resource/budget.h"
#include "telemetry/telemetry_internal.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <utility>

namespace edgeflow::scheduler {
namespace {

ef_status_t fail(std::string* error, ef_status_t status, const char* message) {
    if (error != nullptr) *error = message;
    return status;
}

void copy_detail(char* destination, std::size_t capacity, const std::string& source) {
    if (capacity == 0) return;
    const std::size_t length = source.size() < capacity - 1 ? source.size() : capacity - 1;
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

uint64_t saturating_add(uint64_t left, uint64_t right) {
    if (left > std::numeric_limits<uint64_t>::max() - right) {
        return std::numeric_limits<uint64_t>::max();
    }
    return left + right;
}

telemetry::CorrelationContext telemetry_context_from_input(const TaskInput& input, uint64_t span_id) {
    telemetry::CorrelationContext ctx;
    ctx.run_id = input.telemetry_run_id;
    ctx.trace_id = input.telemetry_trace_id;
    ctx.parent_span_id = input.telemetry_parent_span_id;
    ctx.node_id = input.telemetry_node_id;
    return ctx;
}

ef_telemetry_reason_code_t telemetry_reason(Reason reason) {
    switch (reason) {
        case Reason::None: return EF_TELEMETRY_REASON_NONE;
        case Reason::InvalidDescriptor: return EF_TELEMETRY_REASON_SCHEMA_INVALID;
        case Reason::DeadlineExpired: return EF_TELEMETRY_REASON_DEADLINE_EXPIRED;
        case Reason::DeadlineInfeasible: return EF_TELEMETRY_REASON_DEADLINE_INFEASIBLE;
        case Reason::EstimateUnknown: return EF_TELEMETRY_REASON_ESTIMATE_UNKNOWN;
        case Reason::QueueFull: return EF_TELEMETRY_REASON_QUEUE_FULL;
        case Reason::ClassCap: return EF_TELEMETRY_REASON_CLASS_CAP;
        case Reason::Oversize: return EF_TELEMETRY_REASON_OVERSIZE;
        case Reason::BudgetExhausted: return EF_TELEMETRY_REASON_BUDGET_EXHAUSTED;
        case Reason::ResourceUnavailable: return EF_TELEMETRY_REASON_RESOURCE_UNAVAILABLE;
        case Reason::CancelledRequest: return EF_TELEMETRY_REASON_CANCELLED;
        case Reason::PolicyRejected: return EF_TELEMETRY_REASON_ADMISSION_REJECTED;
        case Reason::ShuttingDown: return EF_TELEMETRY_REASON_CANCELLED;
        default: return EF_TELEMETRY_REASON_UNKNOWN;
    }
}

void emit_admission_event(
    const TaskInput& input,
    uint64_t span_id,
    ef_status_t status,
    int32_t outcome,
    Reason reason,
    uint64_t task_id,
    uint64_t resource_bytes) {
    if (!telemetry::enabled()) return;
    auto event = telemetry::make_base_event(EF_TELEMETRY_EVENT_ADMISSION_DECISION,
                                            telemetry_context_from_input(input, span_id));
    event.span_id = span_id;
    event.task_id = task_id;
    event.task_class = static_cast<uint32_t>(input.task_class);
    event.priority = input.priority;
    event.status = status;
    event.reason_code = telemetry_reason(reason);
    event.admission_outcome = static_cast<uint32_t>(outcome);
    event.resource_estimate_bytes = resource_bytes;
    if (resource_bytes > 0) event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
    telemetry::record_event(event);
}

struct TaskTelemetry {
    uint64_t run_id = 0;
    uint64_t trace_id = 0;
    uint64_t span_id = 0;
    uint64_t parent_span_id = 0;
    uint64_t node_id = 0;
    uint64_t task_id = 0;
    int32_t task_class = 0;
    int32_t priority = 0;
    uint64_t resource_bytes = 0;
    uint64_t queue_wait_ns = 0;
    uint64_t service_ns = 0;
};

TaskTelemetry capture_task(const Task& task) {
    TaskTelemetry t;
    t.run_id = task.telemetry_run_id;
    t.trace_id = task.telemetry_trace_id;
    t.span_id = task.telemetry_span_id;
    t.parent_span_id = task.telemetry_parent_span_id;
    t.node_id = task.telemetry_node_id;
    t.task_id = task.id;
    t.task_class = static_cast<int32_t>(task.task_class);
    t.priority = task.priority;
    t.resource_bytes = task.resource_bytes;
    t.queue_wait_ns = task.queue_wait_ns;
    t.service_ns = task.service_ns;
    return t;
}

void emit_task_event(const TaskTelemetry& task, ef_telemetry_event_code_t code,
                     ef_status_t status, ef_telemetry_reason_code_t reason, uint64_t service_ns,
                     uint64_t queue_wait_ns) {
    if (!telemetry::enabled()) return;
    telemetry::CorrelationContext ctx;
    ctx.run_id = task.run_id;
    ctx.trace_id = task.trace_id;
    ctx.parent_span_id = task.span_id;
    ctx.node_id = task.node_id;
    auto event = telemetry::make_base_event(code, ctx);
    event.span_id = task.span_id;
    event.parent_span_id = task.parent_span_id;
    event.task_id = task.task_id;
    event.task_class = static_cast<uint32_t>(task.task_class);
    event.priority = task.priority;
    event.status = status;
    event.reason_code = reason;
    event.service_ns = service_ns;
    event.queue_wait_ns = queue_wait_ns;
    event.resource_estimate_bytes = task.resource_bytes;
    if (task.resource_bytes > 0) event.resource_provenance = EF_TELEMETRY_PROVENANCE_ESTIMATED;
    telemetry::record_event(event);
}

}  // namespace

ef_status_t Scheduler::create(
    const InternalConfig& config,
    std::shared_ptr<Scheduler>* out_scheduler,
    std::string* error) {
    if (out_scheduler == nullptr) return fail(error, EF_INVALID_ARGUMENT, "scheduler output is null");
    *out_scheduler = nullptr;
    if (config.worker_count < 1 || config.worker_count > 16) {
        return fail(error, EF_INVALID_ARGUMENT, "worker_count must be 1..16");
    }
    if (config.policy.policy_version != EF_SCHEDULER_POLICY_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported scheduler policy version");
    }
    for (int i = 0; i < 3; ++i) {
        if (config.policy.queue_capacity[i] < 1 || config.policy.queue_capacity[i] > 1024) {
            return fail(error, EF_INVALID_ARGUMENT, "queue capacities must be 1..1024");
        }
    }
    if (config.policy.aging_interval_ns == 0) {
        return fail(error, EF_INVALID_ARGUMENT, "aging_interval_ns must be positive");
    }
    if (config.policy.aging_boost_per_interval > static_cast<uint32_t>(kClassCap)) {
        return fail(error, EF_INVALID_ARGUMENT, "aging_boost_per_interval is too large");
    }
    if (config.policy.estimate_confidence_min > 100) {
        return fail(error, EF_INVALID_ARGUMENT, "estimate_confidence_min must be 0..100");
    }
    auto scheduler = std::shared_ptr<Scheduler>(new Scheduler());
    scheduler->policy_ = config.policy;
    scheduler->worker_count_ = config.worker_count;
    scheduler->governor_ = config.governor;
    scheduler->clock_ = config.clock;
    if (!scheduler->clock_) {
        scheduler->clock_ = []() {
            return static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count());
        };
    }
    scheduler->workers_.reserve(config.worker_count);
    for (uint32_t i = 0; i < config.worker_count; ++i) {
        scheduler->workers_.emplace_back(&Scheduler::worker_loop, scheduler.get());
    }
    *out_scheduler = std::move(scheduler);
    return EF_OK;
}

Scheduler::~Scheduler() { shutdown(); }

uint64_t Scheduler::now_ns() const { return clock_ ? clock_() : 0; }

void Scheduler::release_reservation_locked(Task& task) {
    if (governor_ && !task.reservation_id.empty()) {
        governor_->release_resource(task.reservation_id);
        task.reservation_id.clear();
    }
}

void Scheduler::purge_expired_locked(uint64_t now_ns) {
    for (int index = 0; index < 3; ++index) {
        auto& queue = queues_[index];
        for (auto it = queue.begin(); it != queue.end();) {
            Task& task = **it;
            if (task.deadline_abs_ns != 0 && now_ns >= task.deadline_abs_ns) {
                task.state = EF_TASK_STATE_CANCELLED;
                task.result_status = EF_TIMEOUT;
                task.cancel_requested = true;
                task.request_reason = "deadline_expired while queued";
                task.finish_ns = now_ns;
                task.queue_wait_ns = now_ns > task.enqueue_ns ? now_ns - task.enqueue_ns : 0;
                task.service_ns = 0;
                if (task.queue_wait_ns > max_queue_wait_ns_) max_queue_wait_ns_ = task.queue_wait_ns;
                total_queue_wait_ns_ += task.queue_wait_ns;
                release_reservation_locked(task);
                cancelled_total_++;
                expired_removed_total_++;
                it = queue.erase(it);
            } else {
                ++it;
            }
        }
    }
}

std::shared_ptr<Task> Scheduler::select_next_locked(uint64_t now_ns) {
    // Class bands are strict: System > Interactive > Background. Within a class
    // effective priority (base + priority + capped aging) then FIFO sequence.
    for (int index = 2; index >= 0; --index) {
        auto& queue = queues_[index];
        if (queue.empty()) continue;
        std::size_t best = 0;
        int32_t best_effective = std::numeric_limits<int32_t>::min();
        uint64_t best_sequence = std::numeric_limits<uint64_t>::max();
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const Task& task = *queue[i];
            const int32_t effective = effective_priority(
                task.task_class, task.priority, task.enqueue_ns, now_ns, policy_);
            if (effective > best_effective ||
                (effective == best_effective && task.sequence < best_sequence)) {
                best = i;
                best_effective = effective;
                best_sequence = task.sequence;
            }
        }
        std::shared_ptr<Task> chosen = queue[best];
        queue.erase(queue.begin() + static_cast<std::ptrdiff_t>(best));
        return chosen;
    }
    return nullptr;
}

void Scheduler::fail_submit(
    Reason reason,
    const std::string& detail,
    ef_scheduler_decision_t* out_decision,
    std::string* error) {
    const ef_status_t status = status_for_reason(reason);
    if (error != nullptr) *error = detail.empty() ? reason_name(reason) : detail;
    if (out_decision != nullptr) {
        std::memset(out_decision, 0, sizeof(*out_decision));
        out_decision->struct_size = sizeof(*out_decision);
        out_decision->struct_version = EF_SCHEDULER_DECISION_VERSION;
        out_decision->outcome = EF_SCHEDULER_OUTCOME_REJECT;
        out_decision->reason = static_cast<ef_scheduler_reason_t>(reason);
        copy_detail(out_decision->detail, sizeof out_decision->detail, detail);
    }
    (void)status;
}

void Scheduler::fill_decision(
    const AdmissionDecision& decision,
    const Task* task,
    uint64_t sequence,
    uint64_t enqueue_ns,
    int32_t effective_priority_value,
    ef_scheduler_decision_t* out_decision) {
    if (out_decision == nullptr) return;
    std::memset(out_decision, 0, sizeof(*out_decision));
    out_decision->struct_size = sizeof(*out_decision);
    out_decision->struct_version = EF_SCHEDULER_DECISION_VERSION;
    out_decision->outcome = static_cast<ef_scheduler_outcome_t>(decision.outcome);
    out_decision->reason = static_cast<ef_scheduler_reason_t>(decision.reason);
    out_decision->task_id = task ? task->id : 0;
    out_decision->sequence = sequence;
    out_decision->enqueue_ns = enqueue_ns;
    out_decision->effective_priority = effective_priority_value;
    copy_detail(out_decision->detail, sizeof out_decision->detail, decision.detail);
}

void Scheduler::fill_status_locked(const Task& task, ef_scheduler_task_status_t* out_status) const {
    if (out_status == nullptr) return;
    std::memset(out_status, 0, sizeof(*out_status));
    out_status->struct_size = sizeof(*out_status);
    out_status->struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
    copy_detail(out_status->request_id, sizeof out_status->request_id, task.request_id);
    out_status->task_class = static_cast<ef_task_class_t>(task.task_class);
    out_status->priority = task.priority;
    out_status->effective_priority_at_dispatch = task.effective_priority_at_dispatch;
    out_status->state = task.state;
    out_status->result_status = task.result_status;
    out_status->task_id = task.id;
    out_status->sequence = task.sequence;
    out_status->enqueue_ns = task.enqueue_ns;
    out_status->start_ns = task.start_ns;
    out_status->finish_ns = task.finish_ns;
    out_status->queue_wait_ns = task.queue_wait_ns;
    out_status->service_ns = task.service_ns;
    out_status->cancel_requested = task.cancel_requested ? 1u : 0u;
    copy_detail(out_status->reason, sizeof out_status->reason, task.request_reason);
}

ef_status_t Scheduler::submit(
    const TaskInput& input,
    TaskExecutor executor,
    bool cancel_supported,
    std::shared_ptr<Task>* out_task,
    ef_scheduler_decision_t* out_decision,
    std::string* error) {
    if (out_task == nullptr) return fail(error, EF_INVALID_ARGUMENT, "task output is null");
    *out_task = nullptr;

    std::unique_lock<std::mutex> lock(mutex_);
    const uint64_t now = now_ns();
    if (out_decision != nullptr) {
        std::memset(out_decision, 0, sizeof(*out_decision));
        out_decision->struct_size = sizeof(*out_decision);
        out_decision->struct_version = EF_SCHEDULER_DECISION_VERSION;
    }
    if (shutdown_started_ || stopping_) {
        rejected_total_++;
        fail_submit(Reason::ShuttingDown, "scheduler is shutting down", out_decision, error);
        const ef_status_t status = status_for_reason(Reason::ShuttingDown);
        lock.unlock();
        emit_admission_event(input, 0, status, EF_SCHEDULER_OUTCOME_REJECT, Reason::ShuttingDown,
                             0, input.resource_bytes);
        return status;
    }
    purge_expired_locked(now);

    TaskInput evaluated = input;
    evaluated.now_ns = now;
    evaluated.request_id = input.request_id;

    AdmissionSnapshot snapshot;
    snapshot.now_ns = now;
    snapshot.running = running_;
    for (int i = 0; i < 3; ++i) {
        snapshot.queued[i] = static_cast<uint32_t>(queues_[i].size());
    }
    snapshot.queue_wait_ns = 0; // conservative: no manufactured queue-wait estimate
    snapshot.has_resource_governor = governor_ != nullptr;
    if (governor_) {
        snapshot.budget_effective = governor_->budget().effective;
        const resource::AccountingSnapshot accounting = governor_->snapshot();
        snapshot.budget_accounted = saturating_add(accounting.committed, accounting.pending);
    }

    AdmissionDecision decision = evaluate_admission(evaluated, snapshot, policy_);
    if (decision.reason == Reason::DeadlineExpired ||
        decision.reason == Reason::DeadlineInfeasible) {
        deadline_rejects_++;
    } else if (decision.reason == Reason::QueueFull || decision.reason == Reason::ClassCap) {
        queue_full_rejects_++;
    } else if (decision.reason == Reason::BudgetExhausted) {
        budget_rejects_++;
    } else if (decision.reason == Reason::Oversize) {
        oversize_rejects_++;
    } else if (decision.reason == Reason::EstimateUnknown) {
        estimate_rejects_++;
    } else if (decision.reason == Reason::InvalidDescriptor ||
               decision.reason == Reason::PolicyRejected) {
        invalid_rejects_++;
    }
    if (decision.outcome == Outcome::Reject) {
        if (governor_ && input.resource_bytes > 0 &&
            (decision.reason == Reason::BudgetExhausted ||
             decision.reason == Reason::Oversize)) {
            const auto victims = governor_->recommend_eviction(input.resource_bytes);
            if (!victims.empty()) {
                decision.detail += " suggested_victims=";
                for (std::size_t i = 0; i < victims.size() && i < 4; ++i) {
                    if (i != 0) decision.detail += ",";
                    decision.detail += victims[i].id;
                }
            }
        }
        rejected_total_++;
        fail_submit(decision.reason, decision.detail, out_decision, error);
        const ef_status_t status = status_for_reason(decision.reason);
        lock.unlock();
        emit_admission_event(input, 0, status, static_cast<int32_t>(decision.outcome),
                             decision.reason, 0, input.resource_bytes);
        return status;
    }

    const int index = class_index(input.task_class);
    auto task = std::make_shared<Task>();
    task->id = next_task_id_++;
    task->request_id = input.request_id.empty() ? "task-" + std::to_string(task->id) : input.request_id;
    task->task_class = input.task_class;
    task->priority = input.priority;
    task->policy_mode = input.mode;
    task->deadline_abs_ns = decision.deadline_abs_ns;
    task->service_estimate_ns = input.service_estimate_ns;
    task->estimate_confidence = input.estimate_confidence;
    task->resource_bytes = input.resource_bytes;
    task->enqueue_ns = now;
    task->state = EF_TASK_STATE_QUEUED;
    task->cancel_supported = cancel_supported;
    task->executor = std::move(executor);
    task->scheduler = weak_from_this();
    task->telemetry_run_id = input.telemetry_run_id;
    task->telemetry_trace_id = input.telemetry_trace_id;
    task->telemetry_parent_span_id = input.telemetry_parent_span_id;
    task->telemetry_node_id = input.telemetry_node_id;
    if (telemetry::enabled()) task->telemetry_span_id = telemetry::next_span_id();

    if (governor_ && input.resource_bytes > 0) {
        resource::ReservationRequest request;
        request.owner = "scheduler:task:" + std::to_string(task->id);
        request.category = resource::ResourceCategory::WorkingSetReservation;
        request.amount.kind = resource::AmountKind::Estimated;
        request.amount.bytes = input.resource_bytes;
        resource::ReservationResult reserved = governor_->reserve(request);
        if (!reserved.ok) {
            rejected_total_++;
            budget_rejects_++;
            decision.outcome = Outcome::Reject;
            decision.reason = Reason::BudgetExhausted;
            const auto victims = governor_->recommend_eviction(input.resource_bytes);
            decision.detail = "task resource reservation rejected by M4 governor";
            if (!victims.empty()) {
                decision.detail += " suggested_victims=";
                for (std::size_t i = 0; i < victims.size() && i < 4; ++i) {
                    if (i != 0) decision.detail += ",";
                    decision.detail += victims[i].id;
                }
            }
            fail_submit(decision.reason, decision.detail, out_decision, error);
            lock.unlock();
            emit_admission_event(input, task->telemetry_span_id, EF_QUOTA,
                                 EF_SCHEDULER_OUTCOME_REJECT, decision.reason, task->id,
                                 input.resource_bytes);
            return EF_QUOTA;
        }
        const std::string commit = governor_->commit_reservation(reserved.token_id, request.amount);
        if (!commit.empty()) {
            governor_->release_reservation(reserved.token_id);
            rejected_total_++;
            budget_rejects_++;
            fail_submit(Reason::BudgetExhausted, "task resource reservation commit failed",
                        out_decision, error);
            lock.unlock();
            emit_admission_event(input, task->telemetry_span_id, EF_QUOTA,
                                 EF_SCHEDULER_OUTCOME_REJECT, Reason::BudgetExhausted, task->id,
                                 input.resource_bytes);
            return EF_QUOTA;
        }
        task->reservation_id = resource::reservation_resource_id(reserved.token_id);
        governor_->set_pinned(task->reservation_id, true);
    }

    task->sequence = next_sequence_++;
    queues_[index].push_back(task);
    if (decision.outcome == Outcome::Queue) {
        queued_outcome_total_++;
    } else {
        admitted_total_++;
    }
    const int32_t effective = effective_priority(
        input.task_class, input.priority, task->enqueue_ns, now, policy_);
    fill_decision(decision, task.get(), task->sequence, task->enqueue_ns, effective, out_decision);
    *out_task = task;
    if (error != nullptr) error->clear();
    const uint64_t telemetry_span = task->telemetry_span_id;
    const int32_t outcome = static_cast<int32_t>(decision.outcome);
    const Reason telemetry_decision_reason = decision.reason;
    const uint64_t task_id = task->id;
    cv_.notify_all();
    lock.unlock();
    emit_admission_event(input, telemetry_span, EF_OK, outcome, telemetry_decision_reason, task_id,
                         input.resource_bytes);
    return EF_OK;
}

ef_status_t Scheduler::cancel_task(const std::shared_ptr<Task>& task, std::string* error) {
    if (!task) return fail(error, EF_INVALID_HANDLE, "task handle is invalid");
    std::unique_lock<std::mutex> lock(mutex_);
    if (task->state == EF_TASK_STATE_COMPLETED || task->state == EF_TASK_STATE_FAILED) {
        if (error != nullptr) error->clear();
        return EF_OK;
    }
    if (task->state == EF_TASK_STATE_CANCELLED) {
        if (error != nullptr) error->clear();
        return EF_OK;
    }
    const uint64_t now = now_ns();
    cancel_requests_total_++;
    if (task->state == EF_TASK_STATE_QUEUED) {
        const int index = class_index(task->task_class);
        auto& queue = queues_[index];
        for (auto it = queue.begin(); it != queue.end(); ++it) {
            if (it->get() == task.get()) {
                queue.erase(it);
                break;
            }
        }
        task->state = EF_TASK_STATE_CANCELLED;
        task->result_status = EF_CANCELLED;
        task->cancel_requested = true;
        task->request_reason = "cancelled before dispatch";
        task->finish_ns = now;
        task->queue_wait_ns = now > task->enqueue_ns ? now - task->enqueue_ns : 0;
        task->service_ns = 0;
        if (task->queue_wait_ns > max_queue_wait_ns_) max_queue_wait_ns_ = task->queue_wait_ns;
        total_queue_wait_ns_ += task->queue_wait_ns;
        release_reservation_locked(*task);
        cancelled_total_++;
        if (error != nullptr) error->clear();
        cv_.notify_all();
        const TaskTelemetry snapshot = capture_task(*task);
        lock.unlock();
        emit_task_event(snapshot, EF_TELEMETRY_EVENT_TASK_CANCELLED, EF_CANCELLED,
                        EF_TELEMETRY_REASON_CANCELLED, 0, snapshot.queue_wait_ns);
        return EF_OK;
    }
    if (task->state == EF_TASK_STATE_RUNNING) {
        if (!task->cancel_requested) {
            task->cancel_requested = true;
            task->cancel_flag.store(true);
            if (!task->cancel_supported) cancel_unsupported_inflight_total_++;
            task->request_reason = task->cancel_supported
                                       ? "cooperative cancellation requested"
                                       : "cancellation requested; native cancellation unsupported, pending completion";
        }
        if (error != nullptr) error->clear();
        cv_.notify_all();
        const bool cancel_requested = task->cancel_requested;
        const TaskTelemetry snapshot = capture_task(*task);
        lock.unlock();
        if (cancel_requested) {
            emit_task_event(snapshot, EF_TELEMETRY_EVENT_TASK_CANCELLED, EF_CANCELLED,
                            EF_TELEMETRY_REASON_CANCELLED, 0, snapshot.queue_wait_ns);
        }
        return EF_OK;
    }
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Scheduler::wait_task(
    const std::shared_ptr<Task>& task,
    uint64_t timeout_ns,
    ef_scheduler_task_status_t* out_status,
    std::string* error) {
    if (!task) return fail(error, EF_INVALID_HANDLE, "task handle is invalid");
    if (out_status == nullptr) return fail(error, EF_INVALID_ARGUMENT, "status output is null");
    std::unique_lock<std::mutex> lock(mutex_);
    auto terminal = [&task]() {
        return task->state == EF_TASK_STATE_COMPLETED || task->state == EF_TASK_STATE_FAILED ||
               task->state == EF_TASK_STATE_CANCELLED;
    };
    if (timeout_ns > 0 && !terminal()) {
        cv_.wait_for(lock, std::chrono::nanoseconds(timeout_ns), terminal);
    }
    fill_status_locked(*task, out_status);
    const bool done = terminal();
    if (error != nullptr) error->clear();
    return done ? EF_OK : EF_TIMEOUT;
}

ef_status_t Scheduler::task_status(
    const std::shared_ptr<Task>& task,
    ef_scheduler_task_status_t* out_status,
    std::string* error) const {
    if (!task) return fail(error, EF_INVALID_HANDLE, "task handle is invalid");
    if (out_status == nullptr) return fail(error, EF_INVALID_ARGUMENT, "status output is null");
    std::lock_guard<std::mutex> lock(mutex_);
    fill_status_locked(*task, out_status);
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Scheduler::take_output(
    const std::shared_ptr<Task>& task,
    std::shared_ptr<Buffer>* out_output,
    std::string* error) {
    if (out_output == nullptr) return fail(error, EF_INVALID_ARGUMENT, "output pointer is null");
    out_output->reset();
    if (!task) return fail(error, EF_INVALID_HANDLE, "task handle is invalid");
    std::lock_guard<std::mutex> lock(mutex_);
    if (task->state != EF_TASK_STATE_COMPLETED) {
        return fail(error, EF_INVALID_STATE, "task has no completed output");
    }
    if (!task->output) {
        return fail(error, EF_NOT_FOUND, "task has no output buffer or it was already taken");
    }
    *out_output = std::move(task->output);
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t Scheduler::stats(ef_scheduler_stats_t* out_stats, std::string* error) const {
    if (out_stats == nullptr || out_stats->struct_size < sizeof(ef_scheduler_stats_t) ||
        out_stats->struct_version != EF_SCHEDULER_STATS_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, "stats output is null or has invalid structure version");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::memset(out_stats, 0, sizeof(*out_stats));
    out_stats->struct_size = sizeof(*out_stats);
    out_stats->struct_version = EF_SCHEDULER_STATS_VERSION;
    out_stats->policy_version = policy_.policy_version;
    out_stats->worker_count = worker_count_;
    out_stats->queued_background = static_cast<uint32_t>(queues_[0].size());
    out_stats->queued_interactive = static_cast<uint32_t>(queues_[1].size());
    out_stats->queued_system = static_cast<uint32_t>(queues_[2].size());
    out_stats->queued_total = out_stats->queued_background + out_stats->queued_interactive +
                              out_stats->queued_system;
    out_stats->running = running_;
    out_stats->max_running_observed = max_running_observed_;
    out_stats->admitted_total = admitted_total_;
    out_stats->queued_outcome_total = queued_outcome_total_;
    out_stats->completed_total = completed_total_;
    out_stats->failed_total = failed_total_;
    out_stats->cancelled_total = cancelled_total_;
    out_stats->expired_removed_total = expired_removed_total_;
    out_stats->rejected_total = rejected_total_;
    out_stats->queue_full_rejects = queue_full_rejects_;
    out_stats->deadline_rejects = deadline_rejects_;
    out_stats->budget_rejects = budget_rejects_;
    out_stats->oversize_rejects = oversize_rejects_;
    out_stats->estimate_rejects = estimate_rejects_;
    out_stats->invalid_rejects = invalid_rejects_;
    out_stats->cancel_requests_total = cancel_requests_total_;
    out_stats->cancel_unsupported_inflight_total = cancel_unsupported_inflight_total_;
    out_stats->max_queue_wait_ns = max_queue_wait_ns_;
    out_stats->max_service_ns = max_service_ns_;
    out_stats->total_queue_wait_ns = total_queue_wait_ns_;
    out_stats->total_service_ns = total_service_ns_;
    return EF_OK;
}

void Scheduler::worker_loop() {
    for (;;) {
        std::shared_ptr<Task> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            uint64_t now = 0;
            for (;;) {
                now = now_ns();
                purge_expired_locked(now);
                task = select_next_locked(now);
                if (task) break;
                if (stopping_) return;
                cv_.wait(lock);
            }
            task->state = EF_TASK_STATE_RUNNING;
            task->start_ns = now;
            task->effective_priority_at_dispatch = effective_priority(
                task->task_class, task->priority, task->enqueue_ns, now, policy_);
            task->queue_wait_ns = now > task->enqueue_ns ? now - task->enqueue_ns : 0;
            if (task->queue_wait_ns > max_queue_wait_ns_) max_queue_wait_ns_ = task->queue_wait_ns;
            total_queue_wait_ns_ += task->queue_wait_ns;
            running_++;
            if (running_ > max_running_observed_) max_running_observed_ = running_;
            running_tasks_[task->id] = task;
        }
        if (telemetry::enabled()) {
            emit_task_event(capture_task(*task), EF_TELEMETRY_EVENT_TASK_STARTED, EF_OK,
                            EF_TELEMETRY_REASON_NONE, 0, task->queue_wait_ns);
            telemetry::CorrelationContext ctx;
            ctx.run_id = task->telemetry_run_id;
            ctx.trace_id = task->telemetry_trace_id;
            ctx.parent_span_id = task->telemetry_span_id;
            ctx.node_id = task->telemetry_node_id;
            telemetry::set_current_context(ctx);
        }
        std::shared_ptr<Buffer> output;
        std::string error;
        ef_status_t status = EF_OK;
        if (task->executor) {
            status = task->executor(*task, &output, &error);
        }
        telemetry::clear_current_context();
        TaskTelemetry telemetry_snapshot;
        ef_task_state_t telemetry_state = EF_TASK_STATE_RUNNING;
        ef_status_t telemetry_status = EF_OK;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const uint64_t finish = now_ns();
            task->finish_ns = finish;
            task->service_ns = finish > task->start_ns ? finish - task->start_ns : 0;
            if (task->service_ns > max_service_ns_) max_service_ns_ = task->service_ns;
            total_service_ns_ += task->service_ns;
            running_tasks_.erase(task->id);
            if (running_ > 0) running_--;
            if (task->cancel_requested) {
                task->state = EF_TASK_STATE_CANCELLED;
                task->result_status = EF_CANCELLED;
                task->request_reason = task->cancel_supported
                                           ? "cancelled cooperatively"
                                           : "cancelled; native runtime cancellation unsupported, result discarded";
                task->output.reset();
                cancelled_total_++;
            } else if (status == EF_OK) {
                task->state = EF_TASK_STATE_COMPLETED;
                task->result_status = EF_OK;
                task->request_reason = "completed";
                task->output = std::move(output);
                completed_total_++;
            } else {
                task->state = EF_TASK_STATE_FAILED;
                task->result_status = status;
                task->error = error;
                task->request_reason = error.empty() ? "task failed" : error;
                task->output.reset();
                failed_total_++;
            }
            release_reservation_locked(*task);
            telemetry_snapshot = capture_task(*task);
            telemetry_state = task->state;
            telemetry_status = task->result_status;
            cv_.notify_all();
        }
        if (telemetry::enabled()) {
            if (telemetry_state == EF_TASK_STATE_CANCELLED) {
                emit_task_event(telemetry_snapshot, EF_TELEMETRY_EVENT_TASK_COMPLETE, EF_CANCELLED,
                                EF_TELEMETRY_REASON_CANCELLED, telemetry_snapshot.service_ns,
                                telemetry_snapshot.queue_wait_ns);
            } else if (telemetry_state == EF_TASK_STATE_COMPLETED) {
                emit_task_event(telemetry_snapshot, EF_TELEMETRY_EVENT_TASK_COMPLETE, EF_OK,
                                EF_TELEMETRY_REASON_NONE, telemetry_snapshot.service_ns,
                                telemetry_snapshot.queue_wait_ns);
            } else {
                emit_task_event(telemetry_snapshot, EF_TELEMETRY_EVENT_TASK_COMPLETE,
                                telemetry_status, EF_TELEMETRY_REASON_INTERNAL_ERROR,
                                telemetry_snapshot.service_ns, telemetry_snapshot.queue_wait_ns);
            }
        }
    }
}

void Scheduler::shutdown() {
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (shutdown_started_) {
            if (workers_joined_) return;
        } else {
            shutdown_started_ = true;
        }
        stopping_ = true;
        const uint64_t now = now_ns();
        for (int index = 0; index < 3; ++index) {
            for (const auto& task : queues_[index]) {
                if (task->state == EF_TASK_STATE_QUEUED) {
                    task->state = EF_TASK_STATE_CANCELLED;
                    task->result_status = EF_CANCELLED;
                    task->cancel_requested = true;
                    task->request_reason = "scheduler shutting down";
                    task->finish_ns = now;
                    task->queue_wait_ns = now > task->enqueue_ns ? now - task->enqueue_ns : 0;
                    release_reservation_locked(*task);
                    cancelled_total_++;
                }
            }
            queues_[index].clear();
        }
        for (auto& entry : running_tasks_) {
            if (!entry.second->cancel_requested) {
                entry.second->cancel_requested = true;
                entry.second->cancel_flag.store(true);
                if (!entry.second->cancel_supported) cancel_unsupported_inflight_total_++;
            }
        }
        cv_.notify_all();
    }
    for (auto& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    workers_joined_ = true;
    cv_.notify_all();
}

}  // namespace edgeflow::scheduler
