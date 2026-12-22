#pragma once

#include <edgeflow/ef_scheduler.h>

#include "buffer/buffer.h"
#include "resource/governor.h"
#include "scheduler/scheduler_policy.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace edgeflow::scheduler {

using TaskExecutor = std::function<ef_status_t(
    const struct Task& task,
    std::shared_ptr<Buffer>* out_output,
    std::string* error)>;

struct Task {
    uint64_t id = 0;
    std::string request_id;
    TaskClass task_class = TaskClass::Interactive;
    int32_t priority = 0;
    PolicyMode policy_mode = PolicyMode::Strict;
    uint64_t deadline_abs_ns = 0;
    uint64_t service_estimate_ns = 0;
    uint32_t estimate_confidence = 0;
    uint64_t resource_bytes = 0;
    uint64_t sequence = 0;
    uint64_t enqueue_ns = 0;
    uint64_t start_ns = 0;
    uint64_t finish_ns = 0;
    uint64_t queue_wait_ns = 0;
    uint64_t service_ns = 0;
    int32_t effective_priority_at_dispatch = 0;
    std::string request_reason;
    std::string reservation_id;
    std::string error;
    uint64_t telemetry_run_id = 0;
    uint64_t telemetry_trace_id = 0;
    uint64_t telemetry_span_id = 0;
    uint64_t telemetry_parent_span_id = 0;
    uint64_t telemetry_node_id = 0;
    ef_status_t result_status = EF_OK;
    ef_task_state_t state = EF_TASK_STATE_QUEUED;
    bool cancel_requested = false;
    bool cancel_supported = false;
    std::atomic<bool> cancel_flag{false};
    std::shared_ptr<Buffer> output;
    TaskExecutor executor; // empty = metadata/no-op success
    std::weak_ptr<class Scheduler> scheduler;
};

class Scheduler final : public std::enable_shared_from_this<Scheduler> {
public:
    struct InternalConfig {
        PolicyConfig policy;
        uint32_t worker_count = 1;
        std::shared_ptr<resource::ResourceGovernor> governor;
        std::function<uint64_t()> clock; // monotonic nanoseconds
    };

    static ef_status_t create(
        const InternalConfig& config,
        std::shared_ptr<Scheduler>* out_scheduler,
        std::string* error);

    ~Scheduler();

    ef_status_t submit(
        const TaskInput& input,
        TaskExecutor executor,
        bool cancel_supported,
        std::shared_ptr<Task>* out_task,
        ef_scheduler_decision_t* out_decision,
        std::string* error);

    ef_status_t cancel_task(const std::shared_ptr<Task>& task, std::string* error);
    ef_status_t wait_task(
        const std::shared_ptr<Task>& task,
        uint64_t timeout_ns,
        ef_scheduler_task_status_t* out_status,
        std::string* error);
    ef_status_t task_status(
        const std::shared_ptr<Task>& task,
        ef_scheduler_task_status_t* out_status,
        std::string* error) const;
    ef_status_t take_output(
        const std::shared_ptr<Task>& task,
        std::shared_ptr<Buffer>* out_output,
        std::string* error);
    ef_status_t stats(ef_scheduler_stats_t* out_stats, std::string* error) const;
    void shutdown();

    uint64_t now_ns() const;
    const PolicyConfig& policy_config() const { return policy_; }

private:
    friend struct Task;

    Scheduler() = default;

    void worker_loop();
    void purge_expired_locked(uint64_t now_ns);
    std::shared_ptr<Task> select_next_locked(uint64_t now_ns);
    void release_reservation_locked(Task& task);
    void fill_decision(
        const AdmissionDecision& decision,
        const Task* task,
        uint64_t sequence,
        uint64_t enqueue_ns,
        int32_t effective_priority,
        ef_scheduler_decision_t* out_decision);
    void fill_status_locked(const Task& task, ef_scheduler_task_status_t* out_status) const;
    void fail_submit(Reason reason, const std::string& detail, ef_scheduler_decision_t* out_decision,
                     std::string* error);
    ef_status_t map_reason(Reason reason);

    PolicyConfig policy_;
    uint32_t worker_count_ = 1;
    std::shared_ptr<resource::ResourceGovernor> governor_;
    std::function<uint64_t()> clock_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<std::shared_ptr<Task>> queues_[3];
    std::map<uint64_t, std::shared_ptr<Task>> running_tasks_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
    bool shutdown_started_ = false;
    bool workers_joined_ = false;

    uint64_t next_task_id_ = 1;
    uint64_t next_sequence_ = 1;
    uint32_t running_ = 0;
    uint32_t max_running_observed_ = 0;

    uint32_t admitted_total_ = 0;
    uint32_t queued_outcome_total_ = 0;
    uint32_t completed_total_ = 0;
    uint32_t failed_total_ = 0;
    uint32_t cancelled_total_ = 0;
    uint32_t expired_removed_total_ = 0;
    uint32_t rejected_total_ = 0;
    uint32_t queue_full_rejects_ = 0;
    uint32_t deadline_rejects_ = 0;
    uint32_t budget_rejects_ = 0;
    uint32_t oversize_rejects_ = 0;
    uint32_t estimate_rejects_ = 0;
    uint32_t invalid_rejects_ = 0;
    uint32_t cancel_requests_total_ = 0;
    uint32_t cancel_unsupported_inflight_total_ = 0;
    uint64_t max_queue_wait_ns_ = 0;
    uint64_t max_service_ns_ = 0;
    uint64_t total_queue_wait_ns_ = 0;
    uint64_t total_service_ns_ = 0;
};

}  // namespace edgeflow::scheduler
