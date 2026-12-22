/* EdgeFlow M9 Reliability and Adaptive Behavior — additive public C ABI (ADR-0026).
 *
 * Failure taxonomy/recovery classification, bounded deterministic retry
 * decisions, scoped versioned circuit breakers, explicit approved fallback /
 * degradation ladder, measured-signal adaptive policy with hysteresis, and a
 * privacy-safe attempt/transition telemetry publisher. Pure decision functions
 * consume immutable values and return proposals; M3/M4/M5/M6/M8 owners perform
 * runtime/session/registry cleanup and apply changes at safe boundaries.
 */
#ifndef EDGEFLOW_EF_RELIABILITY_H
#define EDGEFLOW_EF_RELIABILITY_H

#include "edgeflow/ef_contract.h"
#include "edgeflow/ef_model.h"
#include "edgeflow/ef_runtime.h"
#include "edgeflow/ef_status.h"
#include "edgeflow/ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EF_RELIABILITY_ERROR_VERSION 1u
#define EF_FAILURE_CONTEXT_VERSION 1u
#define EF_FAILURE_INFO_VERSION 1u
#define EF_RETRY_POLICY_VERSION 1u
#define EF_RETRY_STATE_VERSION 1u
#define EF_RETRY_DECISION_VERSION 1u
#define EF_RELIABILITY_ENGINE_CONFIG_VERSION 1u
#define EF_BREAKER_DECISION_VERSION 1u
#define EF_BREAKER_RECORD_VERSION 1u
#define EF_BREAKER_INFO_VERSION 1u
#define EF_FALLBACK_POLICY_VERSION 1u
#define EF_FALLBACK_CANDIDATE_VERSION 1u
#define EF_FALLBACK_CONTEXT_VERSION 1u
#define EF_FALLBACK_DECISION_VERSION 1u
#define EF_FALLBACK_RECOVERY_DECISION_VERSION 1u
#define EF_ADAPTIVE_SNAPSHOT_VERSION 1u
#define EF_ADAPTIVE_POLICY_VERSION 1u
#define EF_ADAPTIVE_STATE_VERSION 1u
#define EF_ADAPTIVE_DECISION_VERSION 1u
#define EF_RELIABILITY_ATTEMPT_EVENT_VERSION 1u

#define EF_RELIABILITY_MAX_ATTEMPTS 8u
#define EF_RELIABILITY_MAX_SCOPES 64u
#define EF_RELIABILITY_SCOPE_MAX 64u
#define EF_RELIABILITY_STEP_ID_MAX 32u
#define EF_RELIABILITY_MAX_LADDER 8u
#define EF_RELIABILITY_ERROR_FIELD_MAX 48u
#define EF_RELIABILITY_ERROR_MESSAGE_MAX 160u
#define EF_RELIABILITY_THRESHOLD_COUNT 8u

typedef enum ef_failure_class {
    EF_FAILURE_CLASS_UNKNOWN = 0,
    EF_FAILURE_CLASS_TRANSIENT = 1,
    EF_FAILURE_CLASS_PERMANENT = 2,
    EF_FAILURE_CLASS_POLICY = 3,
    EF_FAILURE_CLASS_CAPABILITY_UNKNOWN = 4,
    EF_FAILURE_CLASS_CANCELLATION = 5,
    EF_FAILURE_CLASS_TIMEOUT = 6,
    EF_FAILURE_CLASS_RESOURCE = 7,
    EF_FAILURE_CLASS_TRUST = 8,
    EF_FAILURE_CLASS_RUNTIME = 9,
    EF_FAILURE_CLASS_GRAPH = 10,
    EF_FAILURE_CLASS_LIFECYCLE = 11,
    EF_FAILURE_CLASS_FATAL_INVARIANT = 12
} ef_failure_class_t;

typedef enum ef_operation_boundary {
    EF_OPERATION_BOUNDARY_UNKNOWN = 0,
    EF_OPERATION_BOUNDARY_MODEL_IMPORT = 1,
    EF_OPERATION_BOUNDARY_MODEL_VERIFY = 2,
    EF_OPERATION_BOUNDARY_RESOLVE_MODEL = 3,
    EF_OPERATION_BOUNDARY_RESOLVE_PREDICTOR = 4,
    EF_OPERATION_BOUNDARY_SESSION_LOAD = 5,
    EF_OPERATION_BOUNDARY_RESOURCE_RESERVE = 6,
    EF_OPERATION_BOUNDARY_QUEUE_ADMISSION = 7,
    EF_OPERATION_BOUNDARY_EXECUTE = 8,
    EF_OPERATION_BOUNDARY_OUTPUT_TRANSFER = 9,
    EF_OPERATION_BOUNDARY_GRAPH_NODE = 10,
    EF_OPERATION_BOUNDARY_GRAPH_MERGE = 11,
    EF_OPERATION_BOUNDARY_EXPORT = 12,
    EF_OPERATION_BOUNDARY_APP_LIFECYCLE = 13,
    EF_OPERATION_BOUNDARY_CLEANUP = 14
} ef_operation_boundary_t;

typedef enum ef_operation_idempotency {
    EF_IDEMPOTENCY_UNKNOWN = 0,
    EF_IDEMPOTENCY_IDEMPOTENT = 1,
    EF_IDEMPOTENCY_COMPENSATABLE = 2,
    EF_IDEMPOTENCY_NON_RETRYABLE = 3
} ef_operation_idempotency_t;

typedef enum ef_recovery_owner {
    EF_RECOVERY_OWNER_UNKNOWN = 0,
    EF_RECOVERY_OWNER_M1_MODEL = 1,
    EF_RECOVERY_OWNER_M2_TRUST = 2,
    EF_RECOVERY_OWNER_M3_RUNTIME = 3,
    EF_RECOVERY_OWNER_M4_SESSION = 4,
    EF_RECOVERY_OWNER_M5_SCHEDULER = 5,
    EF_RECOVERY_OWNER_M6_PIPELINE = 6,
    EF_RECOVERY_OWNER_M7_TELEMETRY = 7,
    EF_RECOVERY_OWNER_M8_CONTRACT_PREDICTOR = 8,
    EF_RECOVERY_OWNER_APP_LIFECYCLE = 9,
    EF_RECOVERY_OWNER_RELIABILITY_ENGINE = 10
} ef_recovery_owner_t;

typedef enum ef_recovery_hint {
    EF_RECOVERY_HINT_NONE = 0,
    EF_RECOVERY_HINT_SAFE_RETRY = 1,
    EF_RECOVERY_HINT_RECREATE_SESSION = 2,
    EF_RECOVERY_HINT_RE_RESOLVE = 3,
    EF_RECOVERY_HINT_FALLBACK_ALLOWED = 4,
    EF_RECOVERY_HINT_QUARANTINE_SCOPE = 5,
    EF_RECOVERY_HINT_FIX_CONFIGURATION = 6,
    EF_RECOVERY_HINT_SURFACE_TO_CALLER = 7,
    EF_RECOVERY_HINT_PROBE_CAPABILITY = 8
} ef_recovery_hint_t;

typedef enum ef_user_action {
    EF_USER_ACTION_NONE = 0,
    EF_USER_ACTION_RETRY_LATER = 1,
    EF_USER_ACTION_FIX_INPUT = 2,
    EF_USER_ACTION_CONFIGURE_POLICY = 3,
    EF_USER_ACTION_UPDATE_MODEL_OR_RUNTIME = 4,
    EF_USER_ACTION_CONTACT_SUPPORT = 5,
    EF_USER_ACTION_SURFACE_FATAL = 6
} ef_user_action_t;

#define EF_FAILURE_CTX_FLAG_UNKNOWN_CAPABILITY 1u
#define EF_FAILURE_CTX_FLAG_POLICY_DENIED 2u
#define EF_FAILURE_CTX_FLAG_FATAL_INVARIANT 4u
#define EF_FAILURE_CTX_FLAG_QUARANTINE_CONFLICT 8u
#define EF_FAILURE_CTX_FLAG_ALLOW_MASK 15u

typedef struct ef_failure_context {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FAILURE_CONTEXT_VERSION */
    uint32_t operation;      /* ef_operation_boundary_t */
    uint32_t idempotency;    /* ef_operation_idempotency_t */
    uint32_t side_effects_possible; /* 0/1 */
    uint32_t stable_code;    /* component stable code (e.g. M8 contract error code) */
    uint32_t native_code;    /* safe numeric native/provider code */
    char native_category[33]; /* optional allowlisted token; paths/raw strings rejected/pruned */
    uint32_t flags;          /* EF_FAILURE_CTX_FLAG_* */
} ef_failure_context_t;

typedef struct ef_failure_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FAILURE_INFO_VERSION */
    ef_status_t status;
    uint32_t failure_class;
    uint32_t retryable;      /* policy-independent potential (idempotent + eligible class) */
    uint32_t idempotency;
    uint32_t operation;
    uint32_t cleanup_owner;
    uint32_t recovery_hint;
    uint32_t user_action;
    uint32_t side_effects_possible;
    uint32_t stable_code;
    uint32_t safe_native_code;
    char safe_native_category[33];
    uint32_t telemetry_reason; /* M7 telemetry reason code */
    uint32_t flags; /* bit0 native category pruned; bit1 fatal */
} ef_failure_info_t;

typedef enum ef_retry_action {
    EF_RETRY_ACTION_NO_RETRY = 0,
    EF_RETRY_ACTION_RETRY_AFTER = 1,
    EF_RETRY_ACTION_STOP_ATTEMPT_BUDGET = 2,
    EF_RETRY_ACTION_STOP_DEADLINE = 3,
    EF_RETRY_ACTION_STOP_CANCELLED = 4,
    EF_RETRY_ACTION_STOP_BREAKER_OPEN = 5,
    EF_RETRY_ACTION_STOP_NON_IDEMPOTENT = 6,
    EF_RETRY_ACTION_STOP_UNKNOWN_FAILURE = 7,
    EF_RETRY_ACTION_STOP_FATAL = 8,
    EF_RETRY_ACTION_STOP_POLICY = 9
} ef_retry_action_t;

typedef enum ef_retry_reason {
    EF_RETRY_REASON_NONE = 0,
    EF_RETRY_REASON_ALLOWED = 1,
    EF_RETRY_REASON_ATTEMPT_LIMIT = 2,
    EF_RETRY_REASON_DEADLINE = 3,
    EF_RETRY_REASON_CANCELLED = 4,
    EF_RETRY_REASON_BREAKER_OPEN = 5,
    EF_RETRY_REASON_NON_IDEMPOTENT = 6,
    EF_RETRY_REASON_SIDE_EFFECTS_UNCOMMITTED_UNKNOWN = 7,
    EF_RETRY_REASON_UNKNOWN_FAILURE = 8,
    EF_RETRY_REASON_FATAL = 9,
    EF_RETRY_REASON_NOT_RETRYABLE_CLASS = 10,
    EF_RETRY_REASON_POLICY_INVALID = 11,
    EF_RETRY_REASON_COMPENSATION_REQUIRED = 12
} ef_retry_reason_t;

typedef struct ef_retry_policy {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RETRY_POLICY_VERSION */
    uint32_t policy_version; /* >= 1; stale policy version yields explicit stop */
    uint32_t max_attempts;   /* total attempts including first; 1..EF_RELIABILITY_MAX_ATTEMPTS */
    uint64_t total_time_budget_ns; /* 0 = no extra time budget (deadline still bounded by attempts) */
    uint64_t initial_backoff_ns;
    uint64_t max_backoff_ns; /* cap; >= initial_backoff_ns */
    uint32_t jitter_policy;  /* 1 = deterministic none (only supported v1) */
    uint32_t allow_compensatable_retry; /* 0 default; if 1 decision flags compensation required */
    uint32_t flags; /* must be 0 */
} ef_retry_policy_t;

typedef struct ef_retry_state {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RETRY_STATE_VERSION */
    uint32_t attempts_done;  /* attempts already performed >= 0 */
    uint32_t cancelled;      /* nonzero stops immediately */
    uint32_t breaker_open;   /* nonzero stops immediately */
    uint32_t policy_version; /* must match policy_version */
    uint64_t elapsed_ns;     /* monotonic elapsed at failure */
    uint32_t flags; /* must be 0 */
} ef_retry_state_t;

typedef struct ef_retry_decision {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RETRY_DECISION_VERSION */
    uint32_t action;
    uint32_t reason;
    uint32_t next_attempt;   /* 1-based attempt number for retry; else 0 */
    uint64_t backoff_ns;     /* deterministic capped exponential backoff */
    uint64_t retry_at_offset_ns; /* elapsed_ns + backoff_ns */
    uint32_t cleanup_owner;
    uint32_t flags; /* bit0 compensation required; bit1 policy version stale */
} ef_retry_decision_t;

typedef enum ef_breaker_state {
    EF_BREAKER_STATE_CLOSED = 0,
    EF_BREAKER_STATE_OPEN = 1,
    EF_BREAKER_STATE_HALF_OPEN = 2
} ef_breaker_state_t;

typedef enum ef_breaker_outcome {
    EF_BREAKER_OUTCOME_SUCCESS = 1,
    EF_BREAKER_OUTCOME_FAILURE_TRANSIENT = 2,
    EF_BREAKER_OUTCOME_FAILURE_PERMANENT = 3,
    EF_BREAKER_OUTCOME_TIMEOUT = 4,
    EF_BREAKER_OUTCOME_CANCELLED = 5,
    EF_BREAKER_OUTCOME_EXPECTED_UNSUPPORTED = 6,
    EF_BREAKER_OUTCOME_CALLER_INVALID = 7,
    EF_BREAKER_OUTCOME_UNKNOWN = 8
} ef_breaker_outcome_t;

typedef enum ef_breaker_reason {
    EF_BREAKER_REASON_NONE = 0,
    EF_BREAKER_REASON_CLOSED_ALLOW = 1,
    EF_BREAKER_REASON_OPEN_BLOCKED = 2,
    EF_BREAKER_REASON_COOLDOWN_ELAPSED = 3,
    EF_BREAKER_REASON_HALF_OPEN_PROBE = 4,
    EF_BREAKER_REASON_HALF_OPEN_PROBE_IN_FLIGHT = 5,
    EF_BREAKER_REASON_THRESHOLD_TRIPPED = 6,
    EF_BREAKER_REASON_PROBE_FAILED = 7,
    EF_BREAKER_REASON_PROBE_SUCCEEDED = 8,
    EF_BREAKER_REASON_SUCCESS_RESET = 9,
    EF_BREAKER_REASON_OUTCOME_IGNORED = 10,
    EF_BREAKER_REASON_SCOPE_LIMIT = 11
} ef_breaker_reason_t;

typedef struct ef_reliability_engine_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RELIABILITY_ENGINE_CONFIG_VERSION */
    uint32_t policy_version; /* >= 1 */
    uint32_t failure_threshold; /* 1..16 eligible failures within window trips OPEN */
    uint64_t failure_window_ns; /* 0 = consecutive failures; >0 sliding window */
    uint64_t cooldown_ns;       /* OPEN -> HALF_OPEN after cooldown */
    uint32_t half_open_probe_limit; /* 1..4 concurrent half-open probes */
    uint32_t half_open_successes_required; /* 1..4 successes close breaker */
    uint32_t max_scopes; /* 1..EF_RELIABILITY_MAX_SCOPES */
    uint32_t flags; /* must be 0 */
} ef_reliability_engine_config_t;

typedef struct ef_breaker_decision {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_BREAKER_DECISION_VERSION */
    uint32_t state;          /* ef_breaker_state_t after evaluation */
    uint32_t allowed;        /* 1 = attempt/probe admitted */
    uint32_t probe;          /* 1 if admitted as half-open probe */
    uint32_t transitioned;   /* 1 if state changed during this call */
    uint32_t reason;
    uint32_t failure_count;
    uint64_t cooldown_remaining_ns;
    uint64_t next_allowed_ns; /* 0 if allowed now */
    uint32_t flags;
} ef_breaker_decision_t;

typedef struct ef_breaker_record {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_BREAKER_RECORD_VERSION */
    uint32_t state;          /* ef_breaker_state_t after outcome */
    uint32_t transitioned;
    uint32_t reason;
    uint32_t failure_count;
    uint32_t probe_successes;
    uint64_t cooldown_remaining_ns;
    uint32_t flags;
} ef_breaker_record_t;

typedef struct ef_breaker_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_BREAKER_INFO_VERSION */
    uint32_t state;
    uint32_t failure_count;
    uint32_t probe_successes;
    uint32_t probes_in_flight;
    uint64_t opened_at_ns;
    uint64_t cooldown_until_ns;
    uint32_t policy_version;
    uint32_t flags;
} ef_breaker_info_t;

typedef enum ef_fallback_trigger {
    EF_FALLBACK_TRIGGER_UNSUPPORTED = 1,
    EF_FALLBACK_TRIGGER_RESOURCE_REJECTED = 2,
    EF_FALLBACK_TRIGGER_REPEATED_FAILURE = 3,
    EF_FALLBACK_TRIGGER_PRESSURE = 4,
    EF_FALLBACK_TRIGGER_BREAKER_OPEN = 5
} ef_fallback_trigger_t;

typedef enum ef_fallback_step_kind {
    EF_FALLBACK_STEP_PREFERRED = 1,
    EF_FALLBACK_STEP_SAFE_FALLBACK = 2,
    EF_FALLBACK_STEP_CPU_BACKEND = 3,
    EF_FALLBACK_STEP_LOWER_PRECISION = 4,
    EF_FALLBACK_STEP_LOWER_QUALITY = 5,
    EF_FALLBACK_STEP_ALTERNATIVE_MODEL = 6
} ef_fallback_step_kind_t;

typedef enum ef_fallback_compat {
    EF_FALLBACK_COMPAT_UNKNOWN = 0,
    EF_FALLBACK_COMPAT_COMPATIBLE = 1,
    EF_FALLBACK_COMPAT_INCOMPATIBLE = 2
} ef_fallback_compat_t;

typedef enum ef_fallback_reason {
    EF_FALLBACK_REASON_NONE = 0,
    EF_FALLBACK_REASON_SELECTED_PREFERRED = 1,
    EF_FALLBACK_REASON_SELECTED_FALLBACK = 2,
    EF_FALLBACK_REASON_NO_CANDIDATE = 3,
    EF_FALLBACK_REASON_FALLBACK_NOT_ALLOWED = 4,
    EF_FALLBACK_REASON_UNKNOWN_CAPABILITY = 5,
    EF_FALLBACK_REASON_INCOMPATIBLE = 6,
    EF_FALLBACK_REASON_STALE_SNAPSHOT = 7,
    EF_FALLBACK_REASON_UNTRUSTED = 8,
    EF_FALLBACK_REASON_CONTRACT_MISMATCH = 9,
    EF_FALLBACK_REASON_UNAVAILABLE = 10,
    EF_FALLBACK_REASON_FORBIDDEN_DOWNGRADE = 11,
    EF_FALLBACK_REASON_STEP_NOT_ALLOWED = 12,
    EF_FALLBACK_REASON_SEMANTIC_FLAG_REQUIRED = 13,
    EF_FALLBACK_REASON_QUALITY_BELOW_POLICY = 14
} ef_fallback_reason_t;

typedef struct ef_fallback_policy {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FALLBACK_POLICY_VERSION */
    uint32_t policy_version;
    uint32_t allow_fallback;          /* required for any candidate after preferred */
    uint32_t allow_semantic_change;   /* explicit permission for semantic/quality change */
    uint32_t allow_quality_reduction; /* explicit permission for lower precision/quality models */
    uint32_t allowed_step_mask;       /* optional bitmask by (1<<step_kind); 0 = all declared */
    uint32_t min_quality_rank;        /* 0..100; candidate below rejected */
    uint64_t recovery_dwell_ns;       /* preferred restoration dwell */
    uint32_t flags;                   /* must be 0 */
} ef_fallback_policy_t;

typedef struct ef_fallback_candidate {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FALLBACK_CANDIDATE_VERSION */
    char step_id[EF_RELIABILITY_STEP_ID_MAX + 1];
    uint32_t step_kind; /* ef_fallback_step_kind_t */
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char backend[EF_RUNTIME_BACKEND_MAX + 1];
    char precision[EF_RUNTIME_PRECISION_MAX + 16 + 1];
    uint32_t compatible;       /* ef_fallback_compat_t; UNKNOWN rejected */
    uint32_t trusted;          /* must be 1 */
    uint32_t contract_matches; /* must be 1 (M8 contract check) */
    uint32_t available;        /* must be 1 */
    uint32_t stale_snapshot;   /* must be 0 */
    uint32_t semantic_change;  /* 1 if output semantics/quality differ from preferred */
    uint32_t quality_rank;     /* 0..100 */
    uint32_t flags;            /* must be 0 */
} ef_fallback_candidate_t;

typedef struct ef_fallback_context {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FALLBACK_CONTEXT_VERSION */
    uint32_t trigger;        /* ef_fallback_trigger_t */
    ef_status_t trigger_status; /* original failure preserved in decision */
    uint32_t trigger_failure_class;
    uint32_t flags; /* must be 0 */
} ef_fallback_context_t;

typedef struct ef_fallback_decision {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FALLBACK_DECISION_VERSION */
    uint32_t selected;       /* 1 = candidate chosen; 0 = structured failure */
    uint32_t selected_index; /* 0 preferred, >0 fallback */
    uint32_t reason;
    char step_id[EF_RELIABILITY_STEP_ID_MAX + 1];
    uint32_t step_kind;
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t model_version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char backend[EF_RUNTIME_BACKEND_MAX + 1];
    char precision[EF_RUNTIME_PRECISION_MAX + 16 + 1];
    uint32_t semantic_change;
    uint32_t quality_rank;
    uint32_t trigger;
    ef_status_t trigger_status;
    uint32_t trigger_failure_class;
    uint32_t rejected_count;
    uint32_t rejected_indices[EF_RELIABILITY_MAX_LADDER];
    uint32_t rejected_reasons[EF_RELIABILITY_MAX_LADDER];
    uint32_t flags; /* bit0 selected fallback; bit1 semantics differ */
} ef_fallback_decision_t;

typedef enum ef_fallback_recovery_reason {
    EF_FALLBACK_RECOVERY_ALREADY_PREFERRED = 1,
    EF_FALLBACK_RECOVERY_PREFERRED_NOT_ELIGIBLE = 2,
    EF_FALLBACK_RECOVERY_DWELL_PENDING = 3,
    EF_FALLBACK_RECOVERY_RESTORED = 4,
    EF_FALLBACK_RECOVERY_TIME_INVALID = 5
} ef_fallback_recovery_reason_t;

typedef struct ef_fallback_recovery_decision {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_FALLBACK_RECOVERY_DECISION_VERSION */
    uint32_t restore_preferred; /* 1 = restore now */
    uint32_t keep_current;
    uint32_t reason;
    uint64_t dwell_remaining_ns;
    uint32_t flags;
} ef_fallback_recovery_decision_t;

/* Adaptive signal enums */
typedef enum ef_adaptive_thermal {
    EF_ADAPTIVE_THERMAL_UNKNOWN = 0,
    EF_ADAPTIVE_THERMAL_NOMINAL = 1,
    EF_ADAPTIVE_THERMAL_FAIR = 2,
    EF_ADAPTIVE_THERMAL_SERIOUS = 3,
    EF_ADAPTIVE_THERMAL_CRITICAL = 4,
    EF_ADAPTIVE_THERMAL_SHUTDOWN = 5
} ef_adaptive_thermal_t;

typedef enum ef_adaptive_queue_latency {
    EF_ADAPTIVE_LATENCY_UNKNOWN = 0,
    EF_ADAPTIVE_LATENCY_LOW = 1,
    EF_ADAPTIVE_LATENCY_ELEVATED = 2,
    EF_ADAPTIVE_LATENCY_HIGH = 3
} ef_adaptive_queue_latency_t;

typedef enum ef_adaptive_pressure {
    EF_ADAPTIVE_PRESSURE_UNKNOWN = 0,
    EF_ADAPTIVE_PRESSURE_LOW = 1,
    EF_ADAPTIVE_PRESSURE_MODERATE = 2,
    EF_ADAPTIVE_PRESSURE_HIGH = 3
} ef_adaptive_pressure_t;

typedef enum ef_adaptive_memory {
    EF_ADAPTIVE_MEMORY_UNKNOWN = 0,
    EF_ADAPTIVE_MEMORY_NOMINAL = 1,
    EF_ADAPTIVE_MEMORY_WARNING = 2,
    EF_ADAPTIVE_MEMORY_CRITICAL = 3
} ef_adaptive_memory_t;

typedef enum ef_adaptive_signal_source {
    EF_ADAPTIVE_SOURCE_UNKNOWN = 0,
    EF_ADAPTIVE_SOURCE_PLATFORM = 1,
    EF_ADAPTIVE_SOURCE_APP_DECLARED = 2,
    EF_ADAPTIVE_SOURCE_DERIVED = 3
} ef_adaptive_signal_source_t;

typedef enum ef_adaptive_freshness {
    EF_ADAPTIVE_FRESHNESS_UNKNOWN = 0,
    EF_ADAPTIVE_FRESHNESS_FRESH = 1,
    EF_ADAPTIVE_FRESHNESS_STALE = 2
} ef_adaptive_freshness_t;

#define EF_ADAPTIVE_FLAG_SIGNAL_UNKNOWN 1u
#define EF_ADAPTIVE_FLAG_SIGNAL_STALE 2u
#define EF_ADAPTIVE_FLAG_SIGNAL_CONFLICT 4u
#define EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD 8u
#define EF_ADAPTIVE_FLAG_ALLOW_MASK 15u

typedef struct ef_adaptive_signal {
    uint32_t value;     /* enum per signal; 0 = UNKNOWN */
    uint32_t source;    /* ef_adaptive_signal_source_t */
    uint32_t confidence; /* 0..100 */
    uint32_t freshness; /* ef_adaptive_freshness_t */
    uint64_t age_ns;    /* time since observation at snapshot creation */
} ef_adaptive_signal_t;

typedef struct ef_adaptive_snapshot {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_ADAPTIVE_SNAPSHOT_VERSION */
    uint64_t timestamp_monotonic_ns;
    uint32_t workload_class; /* 0 none, 1 background, 2 interactive, 3 system */
    uint32_t window_ns;      /* observation window > 0 */
    ef_adaptive_signal_t thermal;
    ef_adaptive_signal_t queue_latency;
    ef_adaptive_signal_t admission_pressure;
    ef_adaptive_signal_t memory_pressure;
    uint32_t flags; /* must be 0 */
} ef_adaptive_snapshot_t;

typedef struct ef_adaptive_policy {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_ADAPTIVE_POLICY_VERSION */
    uint32_t policy_version; /* >= 1 */
    uint32_t max_background_concurrency; /* 2..8 */
    uint32_t reduced_background_concurrency; /* 1..max-1 */
    uint32_t allow_defer_best_effort; /* 0/1; required to reach level 2 */
    uint32_t min_signal_confidence; /* 0..100 */
    uint64_t signal_max_age_ns; /* > 0 */
    uint64_t serious_dwell_ns; /* > 0 */
    uint64_t critical_dwell_ns; /* > 0 */
    uint64_t recovery_dwell_ns; /* > 0 */
    uint32_t flags; /* must be 0 */
} ef_adaptive_policy_t;

typedef struct ef_adaptive_state {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_ADAPTIVE_STATE_VERSION */
    uint32_t policy_version; /* must match policy.policy_version */
    uint32_t level;          /* 0 baseline, 1 reduced optional, 2 defer best-effort */
    uint64_t level_since_ns;
    uint32_t pending_level;
    uint32_t pending_since_valid; /* 0/1 */
    uint64_t pending_since_ns;
    uint64_t last_snapshot_ns;
    uint32_t sequence;
    uint32_t flags; /* must be 0 */
} ef_adaptive_state_t;

typedef enum ef_adaptive_action {
    EF_ADAPTIVE_ACTION_NONE = 0,
    EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT = 1,
    EF_ADAPTIVE_ACTION_PROPOSE_UPSHIFT = 2,
    EF_ADAPTIVE_ACTION_HOLD = 3,
    EF_ADAPTIVE_ACTION_DWELL_PENDING = 4
} ef_adaptive_action_t;

typedef enum ef_adaptive_reason {
    EF_ADAPTIVE_REASON_NONE = 0,
    EF_ADAPTIVE_REASON_NOMINAL = 1,
    EF_ADAPTIVE_REASON_HIGH_LOAD = 2,
    EF_ADAPTIVE_REASON_THERMAL_SERIOUS = 3,
    EF_ADAPTIVE_REASON_THERMAL_CRITICAL = 4,
    EF_ADAPTIVE_REASON_MEMORY_PRESSURE = 5,
    EF_ADAPTIVE_REASON_SIGNAL_CONFLICT = 6,
    EF_ADAPTIVE_REASON_SIGNAL_UNKNOWN = 7,
    EF_ADAPTIVE_REASON_SIGNAL_STALE = 8,
    EF_ADAPTIVE_REASON_DWELL_PENDING = 9,
    EF_ADAPTIVE_REASON_RECOVERY_DWELL_PENDING = 10,
    EF_ADAPTIVE_REASON_RECOVERY_DWELL_MET = 11,
    EF_ADAPTIVE_REASON_STAY_DEGRADED = 12,
    EF_ADAPTIVE_REASON_DEFER_NOT_ALLOWED = 13,
    EF_ADAPTIVE_REASON_TIME_REGRESSION = 14,
    EF_ADAPTIVE_REASON_UNKNOWN_BLOCKS_UPSHIFT = 15
} ef_adaptive_reason_t;

typedef struct ef_adaptive_decision {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_ADAPTIVE_DECISION_VERSION */
    uint32_t action;         /* proposal only; owner applies at safe boundary */
    uint32_t current_level;
    uint32_t proposed_level;
    uint32_t background_concurrency; /* proposed slots 0..max */
    uint32_t defer_best_effort;      /* proposed 0/1 */
    uint32_t transitioned;           /* 1 if next_state.level differs */
    uint32_t reason;
    uint32_t flags; /* EF_ADAPTIVE_FLAG_* */
    uint64_t dwell_remaining_ns;
    uint32_t policy_version;
    ef_adaptive_state_t next_state; /* committed only if owner accepts proposal */
} ef_adaptive_decision_t;

typedef enum ef_reliability_error_code {
    EF_RELIABILITY_ERR_NONE = 0,
    EF_RELIABILITY_ERR_INVALID_STRUCT,
    EF_RELIABILITY_ERR_INVALID_ENUM,
    EF_RELIABILITY_ERR_INVALID_FIELD,
    EF_RELIABILITY_ERR_INVALID_POLICY,
    EF_RELIABILITY_ERR_POLICY_VERSION_STALE,
    EF_RELIABILITY_ERR_INVALID_SCOPE,
    EF_RELIABILITY_ERR_SCOPE_LIMIT,
    EF_RELIABILITY_ERR_SCOPE_NOT_FOUND,
    EF_RELIABILITY_ERR_INVALID_OUTCOME,
    EF_RELIABILITY_ERR_INVALID_CANDIDATE,
    EF_RELIABILITY_ERR_CANDIDATE_LIMIT,
    EF_RELIABILITY_ERR_TIME_INVALID,
    EF_RELIABILITY_ERR_PRIVACY
} ef_reliability_error_code_t;

typedef struct ef_reliability_error {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RELIABILITY_ERROR_VERSION */
    ef_status_t status;
    uint32_t code;
    char field[EF_RELIABILITY_ERROR_FIELD_MAX + 1];
    char message[EF_RELIABILITY_ERROR_MESSAGE_MAX]; /* fixed safe text, no raw values */
    uint32_t flags;
} ef_reliability_error_t;

typedef struct ef_reliability_attempt_event {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RELIABILITY_ATTEMPT_EVENT_VERSION */
    uint32_t kind;   /* 1 attempt, 2 breaker transition, 3 quarantine reason */
    uint32_t action; /* ef_retry_action_t or breaker state/reason bucket */
    uint32_t reason; /* ef_retry_reason_t / ef_breaker_reason_t / M7 reason */
    uint32_t failure_class;
    uint32_t attempts_done;
    ef_status_t status;
    uint64_t run_id;
    uint64_t trace_id;
    uint64_t span_id;
    uint64_t parent_span_id;
    uint64_t node_id;
    uint64_t task_id;
    uint64_t session_id;
    uint32_t duration_ns;
    char model_digest[EF_MODEL_DIGEST_HEX + 1]; /* empty or 64 lowercase hex */
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char runtime_build[EF_RUNTIME_BUILD_MAX + 1];
    uint32_t flags;
} ef_reliability_attempt_event_t;

typedef struct ef_reliability_engine ef_reliability_engine_t;

/* A01: pure failure classification / recovery owner / retryability. */
EF_API ef_status_t ef_failure_classify(const ef_status_t status,
                                       const ef_failure_context_t* context,
                                       ef_failure_info_t* out_info,
                                       ef_reliability_error_t* out_error);

/* A02: bounded deterministic retry decision. */
EF_API ef_status_t ef_retry_decide(const ef_retry_policy_t* policy,
                                   const ef_failure_info_t* failure,
                                   const ef_retry_state_t* state,
                                   ef_retry_decision_t* out_decision,
                                   ef_reliability_error_t* out_error);

/* A02: scoped versioned circuit-breaker engine. */
EF_API ef_status_t ef_reliability_engine_create(
    const ef_reliability_engine_config_t* config,
    ef_reliability_engine_t** out_engine, ef_reliability_error_t* out_error);
EF_API void ef_reliability_engine_destroy(ef_reliability_engine_t* engine);
EF_API ef_status_t ef_reliability_engine_allow(ef_reliability_engine_t* engine,
                                               const char* scope_key, uint64_t now_ns,
                                               ef_breaker_decision_t* out_decision,
                                               ef_reliability_error_t* out_error);
EF_API ef_status_t ef_reliability_engine_record(ef_reliability_engine_t* engine,
                                                const char* scope_key, uint32_t outcome,
                                                uint64_t now_ns,
                                                ef_breaker_record_t* out_record,
                                                ef_reliability_error_t* out_error);
EF_API ef_status_t ef_reliability_engine_get_breaker(ef_reliability_engine_t* engine,
                                                     const char* scope_key,
                                                     ef_breaker_info_t* out_info,
                                                     ef_reliability_error_t* out_error);
EF_API ef_status_t ef_reliability_engine_reset_breaker(ef_reliability_engine_t* engine,
                                                       const char* scope_key,
                                                       uint64_t now_ns,
                                                       ef_breaker_info_t* out_info,
                                                       ef_reliability_error_t* out_error);

/* A03: explicit fallback/degradation ladder and preferred recovery dwell. */
EF_API ef_status_t ef_fallback_decide(const ef_fallback_policy_t* policy,
                                      const ef_fallback_candidate_t* candidates,
                                      uint32_t candidate_count,
                                      const ef_fallback_context_t* context,
                                      ef_fallback_decision_t* out_decision,
                                      ef_reliability_error_t* out_error);
EF_API ef_status_t ef_fallback_recovery_decide(
    const ef_fallback_policy_t* policy, uint32_t current_selected_index,
    uint32_t preferred_eligible, uint64_t eligible_since_ns, uint64_t now_ns,
    ef_fallback_recovery_decision_t* out_decision, ef_reliability_error_t* out_error);

/* A04: pure adaptive policy with hysteresis/safe-boundary proposal. */
EF_API ef_status_t ef_adaptive_evaluate(const ef_adaptive_policy_t* policy,
                                        const ef_adaptive_snapshot_t* snapshot,
                                        const ef_adaptive_state_t* state,
                                        ef_adaptive_decision_t* out_decision,
                                        ef_reliability_error_t* out_error);

/* A02/A05: publish bounded privacy-safe attempt/transition/quarantine reason
 * through M7 telemetry (disabled by default; no payloads/raw strings). */
EF_API ef_status_t ef_reliability_publish_attempt(
    const ef_reliability_attempt_event_t* event, ef_reliability_error_t* out_error);

#ifdef __cplusplus
}
#endif

#endif /* EDGEFLOW_EF_RELIABILITY_H */
