#ifndef EDGEFLOW_EF_SCHEDULER_H
#define EDGEFLOW_EF_SCHEDULER_H

#include "ef_export.h"
#include "ef_session.h"
#include "ef_status.h"
#include "ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* M5 — Scheduler and Admission (ADR-0022).
 *
 * One global scheduler owns bounded per-class queues, a fixed worker set and
 * deterministic priority/aging selection. Admission decision is side-effect
 * free policy; resource reservations are requested from the M4 resource
 * governor (estimates only, not OS RSS/GPU guarantees). M5 never owns sessions
 * or closes/evicts them; dispatched tasks use an M4 session lease/execute path
 * (or are metadata/no-op tasks when session == NULL).
 *
 * No callbacks with ambiguous lifetime cross this ABI. Task handles are opaque
 * tokens; stale/duplicate/released handles return EF_INVALID_HANDLE.
 */

#define EF_SCHEDULER_POLICY_VERSION 1u
#define EF_SCHEDULER_CONFIG_VERSION 1u
#define EF_SCHEDULER_TASK_DESC_VERSION 1u
#define EF_SCHEDULER_DECISION_VERSION 1u
#define EF_SCHEDULER_TASK_STATUS_VERSION 1u
#define EF_SCHEDULER_STATS_VERSION 1u
#define EF_SCHEDULER_REQUEST_ID_MAX 64
#define EF_SCHEDULER_DETAIL_MAX 160
#define EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE 1u

typedef struct ef_scheduler ef_scheduler_t;
typedef struct ef_scheduler_task ef_scheduler_task_t;

typedef int32_t ef_task_class_t;
enum {
    EF_TASK_CLASS_BACKGROUND = 1,
    EF_TASK_CLASS_INTERACTIVE = 2,
    EF_TASK_CLASS_SYSTEM = 3
};

typedef int32_t ef_task_policy_mode_t;
enum {
    EF_TASK_POLICY_STRICT = 1,
    EF_TASK_POLICY_BEST_EFFORT = 2
};

typedef int32_t ef_scheduler_outcome_t;
enum {
    EF_SCHEDULER_OUTCOME_ADMIT = 1,
    EF_SCHEDULER_OUTCOME_QUEUE = 2,
    EF_SCHEDULER_OUTCOME_DEFER = 3,
    EF_SCHEDULER_OUTCOME_CANCEL = 4,
    EF_SCHEDULER_OUTCOME_REJECT = 5,
    EF_SCHEDULER_OUTCOME_ADJUST = 6
};

typedef int32_t ef_scheduler_reason_t;
enum {
    EF_SCHEDULER_REASON_NONE = 0,
    EF_SCHEDULER_REASON_INVALID_DESCRIPTOR = 1,
    EF_SCHEDULER_REASON_DEADLINE_EXPIRED = 2,
    EF_SCHEDULER_REASON_DEADLINE_INFEASIBLE = 3,
    EF_SCHEDULER_REASON_ESTIMATE_UNKNOWN = 4,
    EF_SCHEDULER_REASON_QUEUE_FULL = 5,
    EF_SCHEDULER_REASON_CLASS_CAP = 6,
    EF_SCHEDULER_REASON_OVERSIZE = 7,
    EF_SCHEDULER_REASON_BUDGET_EXHAUSTED = 8,
    EF_SCHEDULER_REASON_RESOURCE_UNAVAILABLE = 9,
    EF_SCHEDULER_REASON_CANCELLED_REQUEST = 10,
    EF_SCHEDULER_REASON_POLICY_REJECTED = 11,
    EF_SCHEDULER_REASON_SHUTTING_DOWN = 12
};

typedef int32_t ef_task_state_t;
enum {
    EF_TASK_STATE_QUEUED = 1,
    EF_TASK_STATE_RUNNING = 2,
    EF_TASK_STATE_COMPLETED = 3,
    EF_TASK_STATE_FAILED = 4,
    EF_TASK_STATE_CANCELLED = 5
};

typedef struct ef_scheduler_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SCHEDULER_CONFIG_VERSION */
    ef_session_manager_t* session_manager; /* optional M4 manager; required for resource_bytes */
    uint32_t worker_count; /* 1..16 global workers; no per-graph threads */
    uint32_t queue_capacity_background; /* 1..1024 */
    uint32_t queue_capacity_interactive; /* 1..1024 */
    uint32_t queue_capacity_system; /* 1..1024 */
    uint64_t aging_interval_ns; /* > 0; age = elapsed / interval */
    uint32_t aging_boost_per_interval; /* effective priority cap = class base + 63 */
    uint32_t estimate_confidence_min; /* 0..100 required for known service estimate */
    uint32_t policy_version; /* EF_SCHEDULER_POLICY_VERSION */
    uint32_t flags; /* must be 0 */
} ef_scheduler_config_t;

typedef struct ef_scheduler_task_desc {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SCHEDULER_TASK_DESC_VERSION */
    char request_id[EF_SCHEDULER_REQUEST_ID_MAX + 1]; /* optional; generated when empty */
    ef_task_class_t task_class; /* 1..3; class specific queue capacity */
    int32_t priority; /* 0..31; effective priority = class base + priority + aged boost (cap 63) */
    uint64_t deadline_offset_ns; /* 0 = none; relative to submit time */
    uint64_t service_estimate_ns; /* 0 = unknown */
    uint32_t estimate_confidence; /* 0..100; below min confidence = unknown */
    uint64_t resource_bytes; /* 0 = none; reserved via M4 governor before queue/dispatch */
    ef_task_policy_mode_t policy_mode; /* strict or best-effort */
    ef_session_t* session; /* optional M4 session to execute; NULL = metadata/no-op task */
    const ef_tensor_desc_t* input; /* borrowed at submit, copied; required iff session != NULL */
    uint32_t flags; /* 0 or EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE */
} ef_scheduler_task_desc_t;

typedef struct ef_scheduler_decision {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SCHEDULER_DECISION_VERSION */
    ef_scheduler_outcome_t outcome;
    ef_scheduler_reason_t reason;
    uint64_t task_id;
    uint64_t sequence;
    uint64_t enqueue_ns;
    int32_t effective_priority;
    char detail[EF_SCHEDULER_DETAIL_MAX];
    uint32_t flags; /* must be 0 */
} ef_scheduler_decision_t;

typedef struct ef_scheduler_task_status {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SCHEDULER_TASK_STATUS_VERSION */
    char request_id[EF_SCHEDULER_REQUEST_ID_MAX + 1];
    ef_task_class_t task_class;
    int32_t priority;
    int32_t effective_priority_at_dispatch;
    ef_task_state_t state;
    ef_status_t result_status;
    uint64_t task_id;
    uint64_t sequence;
    uint64_t enqueue_ns;
    uint64_t start_ns;
    uint64_t finish_ns;
    uint64_t queue_wait_ns;
    uint64_t service_ns;
    uint32_t cancel_requested;
    char reason[EF_SCHEDULER_DETAIL_MAX];
    uint32_t flags; /* must be 0 */
} ef_scheduler_task_status_t;

typedef struct ef_scheduler_stats {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SCHEDULER_STATS_VERSION */
    uint32_t policy_version;
    uint32_t worker_count;
    uint32_t queued_background;
    uint32_t queued_interactive;
    uint32_t queued_system;
    uint32_t queued_total;
    uint32_t running;
    uint32_t max_running_observed;
    uint32_t admitted_total;
    uint32_t queued_outcome_total;
    uint32_t completed_total;
    uint32_t failed_total;
    uint32_t cancelled_total;
    uint32_t expired_removed_total;
    uint32_t rejected_total;
    uint32_t queue_full_rejects;
    uint32_t deadline_rejects;
    uint32_t budget_rejects;
    uint32_t oversize_rejects;
    uint32_t estimate_rejects;
    uint32_t invalid_rejects;
    uint32_t cancel_requests_total;
    uint32_t cancel_unsupported_inflight_total;
    uint64_t max_queue_wait_ns;
    uint64_t max_service_ns;
    uint64_t total_queue_wait_ns;
    uint64_t total_service_ns;
    uint32_t flags;
} ef_scheduler_stats_t;

/* Creates the single global scheduler and starts its fixed worker set. */
EF_API ef_status_t ef_scheduler_create(
    const ef_scheduler_config_t* config,
    ef_scheduler_t** out_scheduler
);

/* Stops workers (in-flight work finishes at its safe boundary; results are
 * discarded when cancellation was requested), cancels queued work, joins
 * workers, and releases the scheduler token. NULL is a no-op. */
EF_API void ef_scheduler_destroy(
    ef_scheduler_t* scheduler
);

/* Validates a descriptor and applies admission policy. Accepted tasks reserve
 * resource_bytes through the M4 governor (when configured), enter the bounded
 * per-class queue, and are immediately eligible for the fixed M5 workers. On
 * rejection *out_task is NULL, *out_decision (if provided) carries the outcome
 * and stable reason, and the returned status maps to the reason. */
EF_API ef_status_t ef_scheduler_submit(
    ef_scheduler_t* scheduler,
    const ef_scheduler_task_desc_t* descriptor,
    ef_scheduler_task_t** out_task,
    ef_scheduler_decision_t* out_decision
);

/* Requests cancellation. Queued task -> cancelled immediately (capacity and
 * reservation released). Running task -> cooperative flag set; if the adapter
 * does not support cancellation, cancellation remains pending and the result is
 * discarded when native work returns. Idempotent. Completed/failed tasks are
 * unchanged (completion wins). */
EF_API ef_status_t ef_scheduler_cancel(
    ef_scheduler_task_t* task
);

/* Polls task state. Waits up to timeout_ns (0 = immediate poll) for a terminal
 * state; returns EF_TIMEOUT if still queued/running and fills the status. */
EF_API ef_status_t ef_scheduler_task_wait(
    ef_scheduler_task_t* task,
    uint64_t timeout_ns,
    ef_scheduler_task_status_t* out_status
);

/* Non-blocking status poll; returns EF_OK and fills out_status. */
EF_API ef_status_t ef_scheduler_task_status(
    const ef_scheduler_task_t* task,
    ef_scheduler_task_status_t* out_status
);

/* Takes the completed task's owned output buffer exactly once. Returns
 * EF_NOT_FOUND if the task had no output (no-op or already taken) or was
 * cancelled; output remains caller-owned after task/scheduler release. */
EF_API ef_status_t ef_scheduler_task_take_output(
    ef_scheduler_task_t* task,
    ef_buf_t** out_buf
);

/* Releases the caller's task token. Stale/duplicate release returns
 * EF_INVALID_HANDLE. A running task continues to its safe boundary under M5
 * worker ownership. */
EF_API ef_status_t ef_scheduler_task_release(
    ef_scheduler_task_t* task
);

EF_API ef_status_t ef_scheduler_get_stats(
    const ef_scheduler_t* scheduler,
    ef_scheduler_stats_t* out_stats
);

#ifdef __cplusplus
}
#endif

#endif
