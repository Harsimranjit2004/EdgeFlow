#ifndef EDGEFLOW_EF_SESSION_H
#define EDGEFLOW_EF_SESSION_H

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

/* M4 — Sessions and Leases (ADR-0021).
 *
 * Additive v1 C ABI. One session owns one loaded M3 runtime adapter for an
 * exact pinned M1 model/version/manifest/artifact identity plus runtime build,
 * device/platform facts and execution configuration. Sessions are keyed by the
 * full identity, loaded single-flight, guarded by leases, bounded by configured
 * pool/lease/concurrency limits, and accounted through the EdgeFlow resource
 * governor (accounting estimates, NOT an OS RSS/GPU memory guarantee).
 *
 * All handles are opaque tokens; stale/foreign/double-released handles return
 * EF_INVALID_HANDLE and are never dereferenced. No ExecuTorch type appears here.
 */

#define EF_SESSION_MANAGER_CONFIG_VERSION 1u
#define EF_SESSION_OPEN_OPTIONS_VERSION 1u
#define EF_SESSION_KEY_VERSION 1u
#define EF_SESSION_INFO_VERSION 1u
#define EF_SESSION_MANAGER_STATS_VERSION 1u

#define EF_SESSION_PLATFORM_MAX 64
#define EF_SESSION_CONFIG_MAX 32
#define EF_SESSION_REASON_MAX 160

typedef struct ef_session_manager ef_session_manager_t;
typedef struct ef_session ef_session_t;
typedef struct ef_session_lease ef_session_lease_t;

typedef int32_t ef_session_state_t;
enum {
    EF_SESSION_STATE_UNLOADED = 1,
    EF_SESSION_STATE_LOADING = 2,
    EF_SESSION_STATE_READY = 3,
    EF_SESSION_STATE_DRAINING = 4,
    EF_SESSION_STATE_CLOSED = 5,
    EF_SESSION_STATE_QUARANTINED = 6
};

typedef struct ef_session_manager_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SESSION_MANAGER_CONFIG_VERSION */
    ef_model_registry_t* registry; /* required; manager retains a registry reference */
    uint32_t max_sessions; /* 1..64 global pool capacity */
    uint32_t max_active_leases_per_session; /* 1..16 active runs/guards per session */
    uint32_t max_concurrent_executions; /* 1..256 global adapter execution cap */
    uint32_t quarantine_failure_threshold; /* >= 1 consecutive runtime failures */
    uint64_t memory_budget_bytes; /* > 0 EdgeFlow accounting cap (not OS RSS) */
    uint64_t safety_reserve_bytes; /* < memory_budget_bytes; headroom held back */
    uint64_t model_residency_estimate_bytes; /* > 0 per-session estimate */
    uint64_t runtime_overhead_estimate_bytes; /* per-session estimate; 0 = no entry */
    uint64_t working_set_estimate_bytes; /* > 0 per active lease/run estimate */
    uint32_t flags; /* must be 0 */
} ef_session_manager_config_t;

typedef struct ef_session_open_options {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SESSION_OPEN_OPTIONS_VERSION */
    const char* device_platform; /* required token, e.g. "host-macos-arm64" */
    const char* execution_config; /* required token, e.g. "sync-default" */
    const char* precision; /* required token from manifest precision */
    const char* backend; /* required token from manifest backend */
    uint32_t flags; /* must be 0 */
} ef_session_open_options_t;

typedef struct ef_session_key {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SESSION_KEY_VERSION */
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char artifact_sha256[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_bytes;
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char runtime_version[EF_RUNTIME_VERSION_MAX + 1];
    char build_id[EF_RUNTIME_BUILD_MAX + 1];
    char device_platform[EF_SESSION_PLATFORM_MAX + 1];
    char execution_config[EF_SESSION_CONFIG_MAX + 1];
    char precision[EF_MODEL_TOKEN_MAX + 1];
    char backend[EF_MODEL_TOKEN_MAX + 1];
    char key_digest[EF_MODEL_DIGEST_HEX + 1]; /* SHA-256 of canonical key fields */
} ef_session_key_t;

typedef struct ef_session_info {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SESSION_INFO_VERSION */
    ef_session_key_t key;
    ef_session_state_t state;
    uint32_t active_leases;
    uint32_t max_active_leases;
    uint32_t consecutive_failures;
    uint32_t load_attempt; /* unique per load attempt; late completions rejected */
    uint64_t reserved_model_bytes;
    uint64_t reserved_runtime_overhead_bytes;
    uint64_t reserved_working_set_bytes;
    char quarantine_reason[EF_SESSION_REASON_MAX];
    uint32_t flags; /* must be 0 */
} ef_session_info_t;

typedef struct ef_session_manager_stats {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_SESSION_MANAGER_STATS_VERSION */
    uint32_t sessions_total;
    uint32_t sessions_loading;
    uint32_t sessions_ready;
    uint32_t sessions_draining;
    uint32_t sessions_quarantined;
    uint32_t sessions_closed;
    uint32_t active_leases;
    uint32_t active_executions;
    uint32_t max_active_executions_observed;
    uint32_t load_attempts;
    uint32_t pool_hits;
    uint32_t single_flight_joins;
    uint32_t load_failures;
    uint32_t pressure_events;
    uint64_t budget_bytes; /* current effective EdgeFlow accounting budget */
    uint64_t accounted_bytes; /* committed + pending accounting bytes */
    uint64_t committed_bytes;
    uint64_t pending_bytes;
    uint64_t model_reserved_bytes; /* SharedWeights category estimate */
    uint64_t runtime_overhead_reserved_bytes;
    uint64_t working_set_reserved_bytes;
    uint32_t flags; /* must be 0 */
} ef_session_manager_stats_t;

/* Creates a session manager over a model registry. Validation is fail-closed:
 * bad bounds, zero estimates, safety reserve >= budget or invalid registry
 * handle are rejected without creating a manager. */
EF_API ef_status_t ef_session_manager_create(
    const ef_session_manager_config_t* config,
    ef_session_manager_t** out_manager
);

/* Releases the manager token. Best-effort requests close of all sessions;
 * sessions with active leases finish draining when leases are released. NULL is
 * a no-op. */
EF_API void ef_session_manager_destroy(
    ef_session_manager_t* manager
);

/* Initiates close of every session and rejects new opens. Returns EF_OK only
 * when no session remains loading/draining/quarantined; EF_BUSY when sessions
 * are still active/draining (released handles later finish cleanup). */
EF_API ef_status_t ef_session_manager_shutdown(
    ef_session_manager_t* manager
);

/* Advisory memory pressure: monotonically tightens the effective accounting
 * budget by percent_reduction (1..100), then evicts only idle (zero-lease)
 * READY sessions until accounted bytes fit the new budget where possible.
 * Leased/quarantined/loading sessions are never evicted. Future reservations
 * above the tightened budget fail with EF_QUOTA. Not an OS OOM prevention. */
EF_API ef_status_t ef_session_manager_apply_memory_pressure(
    ef_session_manager_t* manager,
    uint32_t percent_reduction
);

EF_API ef_status_t ef_session_manager_get_stats(
    const ef_session_manager_t* manager,
    ef_session_manager_stats_t* out_stats
);

/* Opens (or joins) the session for an exact pinned M3 resolution + key options.
 * Same-key concurrent callers share one in-flight load and receive the same
 * ready session or the same structured failure; different keys load
 * independently subject to pool/memory limits. Pool full -> EF_QUOTA; closing
 * key -> EF_BUSY; quarantined key -> EF_INVALID_STATE (close it first). */
EF_API ef_status_t ef_session_open(
    ef_session_manager_t* manager,
    const ef_runtime_resolution_t* resolution,
    const ef_session_open_options_t* options,
    ef_session_t** out_session
);

/* Releases the caller's session token (does not by itself close the pooled
 * session). Returns EF_INVALID_HANDLE for stale/duplicate release. */
EF_API ef_status_t ef_session_release(
    ef_session_t* session
);

EF_API ef_status_t ef_session_get_info(
    const ef_session_t* session,
    ef_session_info_t* out_info
);

EF_API ef_status_t ef_session_input_spec(
    const ef_session_t* session,
    ef_tensor_desc_t* out_desc
);

EF_API ef_status_t ef_session_output_spec(
    const ef_session_t* session,
    ef_tensor_desc_t* out_desc
);

/* Requests close. READY with no active leases closes immediately; READY with
 * active leases enters DRAINING, blocks new leases, and closes the adapter
 * once the last lease is released. LOADING sets a cancel/close request so the
 * load thread cleans up; QUARANTINED transitions to CLOSED once idle. Idempotent.
 */
EF_API ef_status_t ef_session_close(
    ef_session_t* session
);

/* Explicit quarantine for unsafe runtime failures: blocks new leases and
 * execution, releases adapter/resources once active leases reach zero, keeps
 * the session unavailable (state QUARANTINED) until ef_session_close. Existing
 * leases may release but must not execute. Recovery = close + reopen fresh. */
EF_API ef_status_t ef_session_quarantine(
    ef_session_t* session,
    const char* reason
);

/* Acquires one lifetime lease on a READY session. Fails EF_BUSY when DRAINING
 * or at the per-session lease limit, EF_QUOTA when the working-set reservation
 * would exceed the accounting budget, EF_INVALID_STATE when closed/quarantined.
 * The caller must release the lease token exactly once. */
EF_API ef_status_t ef_session_lease_acquire(
    ef_session_t* session,
    ef_session_lease_t** out_lease
);

/* Releases a lease exactly once; stale/duplicate tokens return
 * EF_INVALID_HANDLE. Last lease on a DRAINING/QUARANTINED session finalizes
 * close/resource release. */
EF_API ef_status_t ef_session_lease_release(
    ef_session_lease_t* lease
);

/* Executes one input under an acquired lease. The adapter call is serialized
 * per session; a global execution slot is required (else EF_BUSY). Failure
 * counts toward quarantine threshold. Output is an independently owned
 * EdgeFlow buffer usable after lease/session close. */
EF_API ef_status_t ef_session_lease_execute(
    ef_session_lease_t* lease,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf
);

/* Convenience: acquires an internal lease, executes one input, releases the
 * lease on every success/failure path. */
EF_API ef_status_t ef_session_execute(
    ef_session_t* session,
    const ef_tensor_desc_t* input,
    ef_buf_t** out_buf
);

#ifdef __cplusplus
}
#endif

#endif
