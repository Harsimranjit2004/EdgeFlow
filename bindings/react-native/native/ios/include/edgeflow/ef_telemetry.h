#ifndef EDGEFLOW_EF_TELEMETRY_H
#define EDGEFLOW_EF_TELEMETRY_H

#include "ef_export.h"
#include "ef_model.h"
#include "ef_runtime.h"
#include "ef_status.h"
#include "ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* M7 — Observability (ADR-0024).
 *
 * Closed, bounded, privacy-allowlisted telemetry: fixed typed events only,
 * no raw inputs/outputs/tensors/prompts/embeddings/secrets/user IDs/arbitrary
 * paths. Telemetry is one-way and observational; it cannot call back into
 * execution owners, block inference, or change scheduler/admission decisions.
 * Default state is disabled. Local ring storage and optional export are
 * bounded; full ring buffers overwrite/drop oldest events and count losses
 * explicitly.
 */

#define EF_TELEMETRY_SCHEMA_VERSION 1u
#define EF_TELEMETRY_POLICY_VERSION 1u
#define EF_TELEMETRY_CONFIG_VERSION 1u
#define EF_TELEMETRY_EVENT_VERSION 1u
#define EF_TELEMETRY_QUERY_VERSION 1u
#define EF_TELEMETRY_SNAPSHOT_INFO_VERSION 1u
#define EF_TELEMETRY_VALIDATION_VERSION 1u
#define EF_TELEMETRY_REPORT_VERSION 1u
#define EF_TELEMETRY_INSPECTOR_VERSION 1u
#define EF_TELEMETRY_RUN_INSPECTION_VERSION 1u
#define EF_TELEMETRY_EXPORT_RESULT_VERSION 1u

#define EF_TELEMETRY_MIN_CAPACITY 16u
#define EF_TELEMETRY_MAX_CAPACITY 1024u
#define EF_TELEMETRY_HISTOGRAM_BUCKETS 12u
#define EF_TELEMETRY_MIN_STABLE_SAMPLES 20u
#define EF_TELEMETRY_MAX_EXPORT_BATCH 64u
#define EF_TELEMETRY_MAX_SAMPLING_DIVISOR 64u
#define EF_TELEMETRY_EVENT_CODE_COUNT 16u

typedef struct ef_telemetry ef_telemetry_t;

typedef int32_t ef_telemetry_event_code_t;
enum {
    EF_TELEMETRY_EVENT_RUN_START = 1,
    EF_TELEMETRY_EVENT_RUN_END = 2,
    EF_TELEMETRY_EVENT_NODE_START = 3,
    EF_TELEMETRY_EVENT_NODE_END = 4,
    EF_TELEMETRY_EVENT_ADMISSION_DECISION = 5,
    EF_TELEMETRY_EVENT_TASK_STARTED = 6,
    EF_TELEMETRY_EVENT_TASK_COMPLETE = 7,
    EF_TELEMETRY_EVENT_TASK_CANCELLED = 8,
    EF_TELEMETRY_EVENT_SESSION_OPEN = 9,
    EF_TELEMETRY_EVENT_SESSION_EXECUTED = 10,
    EF_TELEMETRY_EVENT_SESSION_EVICTED = 11,
    EF_TELEMETRY_EVENT_SESSION_CLOSED = 12,
    EF_TELEMETRY_EVENT_SESSION_QUARANTINED = 13,
    EF_TELEMETRY_EVENT_RESOURCE_PRESSURE = 14,
    EF_TELEMETRY_EVENT_ERROR = 15,
    EF_TELEMETRY_EVENT_EXPORT_STATUS = 16
};

typedef int32_t ef_telemetry_reason_code_t;
enum {
    EF_TELEMETRY_REASON_NONE = 0,
    EF_TELEMETRY_REASON_DEADLINE_EXPIRED = 1,
    EF_TELEMETRY_REASON_DEADLINE_INFEASIBLE = 2,
    EF_TELEMETRY_REASON_ESTIMATE_UNKNOWN = 3,
    EF_TELEMETRY_REASON_QUEUE_FULL = 4,
    EF_TELEMETRY_REASON_CLASS_CAP = 5,
    EF_TELEMETRY_REASON_OVERSIZE = 6,
    EF_TELEMETRY_REASON_BUDGET_EXHAUSTED = 7,
    EF_TELEMETRY_REASON_RESOURCE_UNAVAILABLE = 8,
    EF_TELEMETRY_REASON_CANCELLED = 9,
    EF_TELEMETRY_REASON_ADMISSION_REJECTED = 10,
    EF_TELEMETRY_REASON_CONDITION_SKIPPED = 11,
    EF_TELEMETRY_REASON_UPSTREAM_FAILED = 12,
    EF_TELEMETRY_REASON_ALL_INPUTS_SKIPPED = 13,
    EF_TELEMETRY_REASON_FAIL_FAST = 14,
    EF_TELEMETRY_REASON_PREDICATE_ERROR = 15,
    EF_TELEMETRY_REASON_TOLERATED_FAILURE = 16,
    EF_TELEMETRY_REASON_SESSION_EVICTED = 17,
    EF_TELEMETRY_REASON_SESSION_QUARANTINED = 18,
    EF_TELEMETRY_REASON_MEMORY_PRESSURE = 19,
    EF_TELEMETRY_REASON_EXPORT_REJECTED = 20,
    EF_TELEMETRY_REASON_SCHEMA_INVALID = 21,
    EF_TELEMETRY_REASON_INTERNAL_ERROR = 22,
    EF_TELEMETRY_REASON_UNKNOWN = 23
};

typedef int32_t ef_telemetry_provenance_t;
enum {
    EF_TELEMETRY_PROVENANCE_UNKNOWN = 0,
    EF_TELEMETRY_PROVENANCE_MEASURED = 1,
    EF_TELEMETRY_PROVENANCE_ESTIMATED = 2,
    EF_TELEMETRY_PROVENANCE_CONFIGURED = 3
};

typedef int32_t ef_telemetry_backend_t;
enum {
    EF_TELEMETRY_BACKEND_UNKNOWN = 0,
    EF_TELEMETRY_BACKEND_CPU = 1,
    EF_TELEMETRY_BACKEND_GPU = 2,
    EF_TELEMETRY_BACKEND_NPU = 3
};

#define EF_TELEMETRY_EVENT_FLAG_COLD 1u
#define EF_TELEMETRY_EVENT_FLAG_PARTIAL 2u
#define EF_TELEMETRY_EVENT_FLAG_ALLOWED_MASK 3u

typedef int32_t ef_telemetry_validation_code_t;
enum {
    EF_TELEMETRY_VALIDATION_OK = 0,
    EF_TELEMETRY_VALIDATION_UNSUPPORTED_SCHEMA = 1,
    EF_TELEMETRY_VALIDATION_INVALID_FIELD = 2,
    EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY = 3,
    EF_TELEMETRY_VALIDATION_OVER_BOUND = 4
};

/* Closed typed event. Fixed arrays only; no payload pointers/bytes, free-form
 * strings, user IDs or paths exist. model_digest is empty or lowercase SHA-256
 * hex; runtime_id/runtime_build are empty or strict allowlisted tokens. */
typedef struct ef_telemetry_event {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_EVENT_VERSION */
    ef_telemetry_event_code_t event_code;
    uint32_t flags; /* COLD/PARTIAL bits */
    uint64_t timestamp_monotonic_ns;
    uint64_t wall_clock_unix_ns; /* display only, non-authoritative */
    uint64_t trace_id;
    uint64_t span_id;
    uint64_t parent_span_id;
    uint64_t run_id;
    uint64_t node_id;
    uint64_t task_id;
    uint64_t session_id;
    uint64_t queue_wait_ns;
    uint64_t service_ns;
    uint64_t duration_ns;
    uint64_t load_ns;
    uint64_t resource_estimate_bytes;
    ef_telemetry_provenance_t resource_provenance;
    ef_telemetry_backend_t backend_observed;
    ef_status_t status;
    ef_telemetry_reason_code_t reason_code;
    uint32_t node_state; /* 0 none; 1 succeeded 2 failed 3 cancelled 4 skipped */
    uint32_t run_status; /* 0 none; 1 completed 2 partial 3 failed 4 cancelled 5 deadline 6 skipped */
    uint32_t admission_outcome; /* 0 none; 1 admit 2 queue 3 defer 4 cancel 5 reject 6 adjust */
    uint32_t task_class; /* 0 none or 1..3 */
    int32_t priority; /* 0..31 */
    ef_dtype_t output_dtype; /* metadata only; no tensor values */
    uint32_t output_rank; /* 0..EF_MAX_TENSOR_RANK */
    uint64_t output_dims[EF_MAX_TENSOR_RANK];
    char model_digest[EF_MODEL_DIGEST_HEX + 1]; /* empty or 64-hex */
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char runtime_build[EF_RUNTIME_BUILD_MAX + 1];
    uint32_t reserved0; /* must be 0 */
} ef_telemetry_event_t;

typedef struct ef_telemetry_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_CONFIG_VERSION */
    uint32_t enabled; /* default 0; nonzero enables local bounded telemetry */
    uint32_t export_enabled; /* default 0; nonzero allows pull-based export */
    uint32_t capacity; /* 16..1024 records; default 256 */
    uint32_t export_batch_max; /* 1..64 records per export pull; default 16 */
    uint64_t export_min_interval_ns; /* 0 = no extra rate limit between pulls */
    uint32_t sampling_divisor; /* 1..64; deterministic 1/N for NODE_START only */
    uint32_t flags; /* must be 0 */
} ef_telemetry_config_t;

typedef struct ef_telemetry_validation {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_VALIDATION_VERSION */
    ef_status_t status;
    ef_telemetry_validation_code_t code;
    uint32_t field_id; /* numeric field identifier for diagnostics; 0 none */
    uint32_t flags;
} ef_telemetry_validation_t;

typedef struct ef_telemetry_query {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_QUERY_VERSION */
    uint64_t run_id; /* 0 = any */
    uint64_t trace_id; /* 0 = any */
    ef_telemetry_event_code_t event_code; /* 0 = any */
    uint32_t flags; /* must be 0 */
} ef_telemetry_query_t;

typedef struct ef_telemetry_snapshot_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_SNAPSHOT_INFO_VERSION */
    uint32_t capacity;
    uint32_t stored;
    uint32_t returned;
    uint32_t total_matched;
    uint32_t events_seen;
    uint32_t events_accepted;
    uint32_t dropped_invalid;
    uint32_t dropped_overflow;
    uint32_t dropped_sampled;
    uint32_t partial_evidence; /* 1 when any event loss occurred */
    uint32_t incomplete; /* 1 when run query lacks run start/end or evidence partial */
    uint32_t flags;
} ef_telemetry_snapshot_info_t;

typedef struct ef_telemetry_latency_summary {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_REPORT_VERSION */
    uint32_t sample_count;
    uint32_t dropped_sample_count; /* global dropped events (not attributable per histogram) */
    uint32_t overflow_count; /* samples in >= last bucket bound (>= 1s) */
    uint32_t small_sample_warning; /* 1 when sample_count < 20 */
    ef_telemetry_provenance_t provenance; /* MEASURED for durations */
    uint32_t flags; /* bit0 no samples, bit1 partial evidence */
    uint64_t min_ns;
    uint64_t max_ns;
    uint64_t total_ns;
    uint64_t bucket_upper_ns[EF_TELEMETRY_HISTOGRAM_BUCKETS];
    uint64_t bucket_counts[EF_TELEMETRY_HISTOGRAM_BUCKETS];
    uint64_t p50_upper_ns; /* conservative bucket upper bound; 0 if unstable/empty */
    uint64_t p95_upper_ns; /* conservative bucket upper bound; 0 if unstable/empty */
    uint32_t reserved; /* 0 */
} ef_telemetry_latency_summary_t;

typedef struct ef_telemetry_report {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_REPORT_VERSION */
    uint32_t schema_version;
    uint32_t policy_version;
    uint32_t config_version;
    uint32_t enabled;
    uint32_t export_enabled;
    uint32_t flags; /* bit0 partial evidence, bit1 small samples present */
    uint64_t event_counts[EF_TELEMETRY_EVENT_CODE_COUNT];
    uint32_t records_capacity;
    uint32_t records_stored;
    uint32_t events_seen;
    uint32_t events_accepted;
    uint32_t events_dropped_invalid;
    uint32_t events_dropped_overflow;
    uint32_t events_dropped_sampled;
    uint32_t export_rejected_invalid;
    uint32_t export_batches;
    uint32_t export_records;
    uint32_t export_rate_limited_count;
    uint32_t export_missed_records;
    uint64_t export_bytes;
    uint32_t runs_started;
    uint32_t runs_completed;
    uint32_t runs_partial;
    uint32_t runs_failed;
    uint32_t runs_cancelled;
    uint32_t runs_skipped;
    uint32_t nodes_started;
    uint32_t nodes_succeeded;
    uint32_t nodes_failed;
    uint32_t nodes_cancelled;
    uint32_t nodes_skipped;
    uint32_t admission_total;
    uint32_t admission_admit;
    uint32_t admission_queue;
    uint32_t admission_reject;
    uint32_t tasks_started;
    uint32_t tasks_completed;
    uint32_t tasks_failed;
    uint32_t tasks_cancelled;
    uint32_t session_opens;
    uint32_t session_executions;
    uint32_t session_evictions;
    uint32_t session_closures;
    uint32_t session_quarantines;
    uint32_t backend_observed_unknown;
    uint32_t backend_observed_known;
    uint32_t last_backend_observed;
    uint32_t memory_provenance; /* ESTIMATED/UNKNOWN/MEASURED/CONFIGURED */
    uint32_t last_admission_outcome;
    uint32_t last_admission_reason;
    uint32_t last_failure_reason;
    uint32_t last_reason_code;
    ef_status_t last_status;
    uint64_t resource_estimate_total_bytes;
    ef_telemetry_latency_summary_t queue_wait;
    ef_telemetry_latency_summary_t service_cold;
    ef_telemetry_latency_summary_t service_warm;
    ef_telemetry_latency_summary_t session_load;
    ef_telemetry_latency_summary_t pipeline_latency;
    uint32_t reserved; /* 0 */
} ef_telemetry_report_t;

typedef struct ef_telemetry_inspector {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_INSPECTOR_VERSION */
    uint32_t schema_version;
    uint32_t policy_version;
    uint32_t config_version;
    uint32_t enabled;
    uint32_t export_enabled;
    uint32_t flags; /* bit0 partial evidence, bit1 export errors observed */
    uint32_t capacity;
    uint32_t stored;
    uint32_t events_seen;
    uint32_t events_accepted;
    uint32_t dropped_invalid;
    uint32_t dropped_overflow;
    uint32_t dropped_sampled;
    uint32_t partial_evidence;
    uint32_t latest_event_code;
    uint64_t latest_run_id;
    uint64_t latest_trace_id;
    uint32_t last_admission_outcome;
    uint32_t last_admission_reason;
    uint32_t last_failure_reason;
    uint32_t last_reason_code;
    ef_status_t last_status;
    uint32_t last_backend_observed;
    uint32_t backend_observed_unknown;
    uint32_t backend_observed_known;
    uint32_t memory_provenance;
    uint64_t resource_estimate_total_bytes;
    uint32_t runs_completed;
    uint32_t runs_partial;
    uint32_t runs_failed;
    uint32_t runs_cancelled;
    uint32_t runs_skipped;
    uint32_t nodes_succeeded;
    uint32_t nodes_failed;
    uint32_t nodes_cancelled;
    uint32_t nodes_skipped;
    uint32_t session_evictions;
    uint32_t session_quarantines;
    uint32_t export_records;
    uint32_t export_rate_limited_count;
    uint32_t export_rejected_invalid;
    uint32_t reserved; /* 0 */
} ef_telemetry_inspector_t;

typedef struct ef_telemetry_run_inspection {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_RUN_INSPECTION_VERSION */
    uint64_t run_id;
    uint64_t trace_id;
    uint32_t run_started;
    uint32_t run_finished;
    uint32_t incomplete; /* missing start/end or dropped evidence */
    uint32_t partial_evidence; /* global event loss occurred */
    uint32_t record_count;
    uint32_t node_started_count;
    uint32_t node_finished_count;
    uint32_t nodes_succeeded;
    uint32_t nodes_failed;
    uint32_t nodes_cancelled;
    uint32_t nodes_skipped;
    uint32_t task_events;
    uint32_t session_events;
    uint32_t terminal_run_status;
    ef_status_t terminal_status;
    uint32_t reason_code;
    uint64_t pipeline_duration_ns;
    uint32_t flags;
} ef_telemetry_run_inspection_t;

typedef struct ef_telemetry_export_result {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TELEMETRY_EXPORT_RESULT_VERSION */
    uint32_t records_exported;
    uint32_t bytes_written;
    uint32_t records_skipped_invalid;
    uint32_t rate_limited;
    uint32_t remaining_estimate;
    uint64_t next_sequence;
    uint32_t flags;
} ef_telemetry_export_result_t;

/* Creates and activates the process-wide telemetry sink; disabled config
 * returns a valid handle with minimal allocation and early-return hooks. */
EF_API ef_status_t ef_telemetry_configure(
    const ef_telemetry_config_t* config,
    ef_telemetry_t** out_telemetry
);

/* Disables hooks if this handle is active, releases token. NULL is a no-op. */
EF_API void ef_telemetry_destroy(ef_telemetry_t* telemetry);

/* Pure schema/privacy validation (no sink mutation); rejects unknown
 * schema/fields, forbidden strings/paths/user identifiers, over-bound fields. */
EF_API ef_status_t ef_telemetry_validate_event(
    const ef_telemetry_event_t* event,
    ef_telemetry_validation_t* out_validation
);

/* Emits a validated closed event. Disabled returns EF_OK early. Full ring
 * overwrites/drops the oldest event and counts the loss (EF_OK for internal
 * hooks; public emit returns EF_QUOTA if the event could not be retained only
 * on hard rejection paths); invalid/privacy-rejected events drop without
 * altering execution; oversize/schema issues return structured status. Never
 * calls back into inference owners or changes a scheduler decision. */
EF_API ef_status_t ef_telemetry_emit(
    ef_telemetry_t* telemetry,
    const ef_telemetry_event_t* event
);

/* Read-only local inspection snapshot of bounded ring records (oldest to
 * newest) matching optional run_id/trace_id/event_code filters. */
EF_API ef_status_t ef_telemetry_snapshot(
    ef_telemetry_t* telemetry,
    const ef_telemetry_query_t* query,
    ef_telemetry_event_t* out_records,
    uint32_t capacity,
    ef_telemetry_snapshot_info_t* out_info
);

/* Metrics/histograms report with sample counts, losses, provenance and
 * conservative bucket-upper percentile bounds (small samples warned). */
EF_API ef_status_t ef_telemetry_report(
    ef_telemetry_t* telemetry,
    ef_telemetry_report_t* out_report
);

/* Read-only inspector health/provenance snapshot (known/estimated/unknown). */
EF_API ef_status_t ef_telemetry_inspect(
    ef_telemetry_t* telemetry,
    ef_telemetry_inspector_t* out_inspector
);

/* Reconstructs a run lifecycle from correlated IDs; flags missing start/end
 * and partial evidence instead of fabricating spans. */
EF_API ef_status_t ef_telemetry_inspect_run(
    ef_telemetry_t* telemetry,
    uint64_t run_id,
    ef_telemetry_run_inspection_t* out_inspection
);

/* Optional pull-based export: off by default, rate-limited, bounded batch,
 * revalidates schema/privacy allowlist per record, returns canonical closed
 * key=value lines. Does not block inference or retain retry queues. */
EF_API ef_status_t ef_telemetry_export_pull(
    ef_telemetry_t* telemetry,
    char* out_buffer,
    size_t capacity,
    ef_telemetry_export_result_t* out_result
);

#ifdef __cplusplus
}
#endif

#endif
