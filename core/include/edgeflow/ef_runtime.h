#ifndef EDGEFLOW_EF_RUNTIME_H
#define EDGEFLOW_EF_RUNTIME_H

#include "ef_export.h"
#include "ef_model.h"
#include "ef_status.h"
#include "ef_trust.h"
#include "ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* M3 — Runtime Adapter (ADR-0020).
 *
 * Additive v1 C ABI: provenance-bearing runtime capabilities, staleness checks,
 * pinned model/runtime resolution over the M1 registry, and predictor creation
 * that loads and executes the pinned M1 artifact through the registered
 * production runtime adapter (M0 predictor path unchanged).
 *
 * All types here are runtime-neutral. ExecuTorch headers/types/errors never
 * appear in public headers or handles.
 */

#define EF_RUNTIME_CAPABILITIES_VERSION 1u
#define EF_RUNTIME_RESOLUTION_VERSION 1u

#define EF_RUNTIME_ID_MAX 32
#define EF_RUNTIME_VERSION_MAX 32
#define EF_RUNTIME_BUILD_MAX 64
#define EF_RUNTIME_REPORT_MAX 64
#define EF_RUNTIME_SOURCE_MAX 96
#define EF_RUNTIME_BACKEND_MAX 32
#define EF_RUNTIME_MAX_FORMATS 8
#define EF_RUNTIME_FORMAT_MAX 16
#define EF_RUNTIME_MAX_PRECISIONS 8
#define EF_RUNTIME_PRECISION_MAX 16
#define EF_RUNTIME_MAX_DTYPES 8
#define EF_RUNTIME_MAX_OPS 32
#define EF_RUNTIME_OP_MAX 64
#define EF_RUNTIME_DETAIL_MAX 192

/* M3 resolver reason bits (upper 16 bits avoid colliding with EF_MODEL_REASON_*). */
enum {
    EF_RUNTIME_REASON_NOT_INSTALLED = 1u << 16,
    EF_RUNTIME_REASON_TRUST_UNVERIFIED = 1u << 17,
    EF_RUNTIME_REASON_TRUST_MISMATCH = 1u << 18,
    EF_RUNTIME_REASON_RUNTIME_UNAVAILABLE = 1u << 19,
    EF_RUNTIME_REASON_STALE_SNAPSHOT = 1u << 20,
    EF_RUNTIME_REASON_OPERATOR_UNKNOWN = 1u << 21,
    EF_RUNTIME_REASON_OPERATOR_LISTED_UNSUPPORTED = 1u << 22,
    EF_RUNTIME_REASON_ARTIFACT_MISSING = 1u << 23,
    EF_RUNTIME_REASON_DIGEST_CHANGED = 1u << 24
};

/* Provenance-bearing runtime capability snapshot.
 *
 * `configured_backend` is a build/configuration preference, never proof of
 * execution placement; `observed_backend` is "unknown" unless runtime
 * instrumentation proves it. `operator_inventory_known == 0` means operator
 * support is UNKNOWN (probe-needed), never supported or unsupported.
 * `snapshot_key` is the SHA-256 hex of the canonical capability facts, written
 * by ef_runtime_capabilities_finalize / ef_runtime_probe_capabilities. */
typedef struct ef_runtime_capabilities {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RUNTIME_CAPABILITIES_VERSION */
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char runtime_version[EF_RUNTIME_VERSION_MAX + 1];
    char build_id[EF_RUNTIME_BUILD_MAX + 1];
    char report_version[EF_RUNTIME_REPORT_MAX + 1];
    uint32_t runtime_abi_version; /* >= 1 */
    uint32_t runtime_major;
    uint32_t runtime_minor;
    uint32_t runtime_patch;
    char source[EF_RUNTIME_SOURCE_MAX + 1];
    uint32_t confidence; /* 0..100 */
    char snapshot_key[EF_MODEL_DIGEST_HEX + 1];
    uint32_t supported_format_count;
    char supported_formats[EF_RUNTIME_MAX_FORMATS][EF_RUNTIME_FORMAT_MAX + 1];
    uint32_t supported_precision_count;
    char supported_precisions[EF_RUNTIME_MAX_PRECISIONS][EF_RUNTIME_PRECISION_MAX + 16 + 1];
    uint32_t supported_dtype_count;
    ef_dtype_t supported_dtypes[EF_RUNTIME_MAX_DTYPES];
    uint32_t operator_inventory_known; /* 0 = unknown inventory, 1 = known list */
    uint32_t supported_op_count;
    char supported_ops[EF_RUNTIME_MAX_OPS][EF_RUNTIME_OP_MAX + 1];
    /* Indexed by EF_MODEL_CAP_* bit index: 0 UNKNOWN, 1 UNSUPPORTED, 2 SUPPORTED. */
    uint8_t capability_state[EF_MODEL_CAPABILITY_COUNT];
    char configured_backend[EF_RUNTIME_BACKEND_MAX + 1];
    char observed_backend[EF_RUNTIME_BACKEND_MAX + 1];
    uint32_t flags; /* must be 0 */
} ef_runtime_capabilities_t;

/* Pinned model/runtime resolution result. `verdict == EF_MODEL_VERDICT_COMPATIBLE`
 * (with `reasons == 0`) means the exact model/version/variant/manifest digest
 * and artifact identity is eligible for the exact runtime snapshot. Unknown
 * facts yield PROBE_NEEDED and are not eligible for automatic selection. */
typedef struct ef_runtime_resolution {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_RUNTIME_RESOLUTION_VERSION */
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char artifact_sha256[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_bytes;
    char runtime_id[EF_RUNTIME_ID_MAX + 1];
    char runtime_version[EF_RUNTIME_VERSION_MAX + 1];
    char build_id[EF_RUNTIME_BUILD_MAX + 1];
    char snapshot_key[EF_MODEL_DIGEST_HEX + 1];
    ef_model_state_t state;
    ef_model_verdict_t verdict;
    uint32_t reasons; /* EF_MODEL_REASON_* | EF_RUNTIME_REASON_* */
    char detail[EF_RUNTIME_DETAIL_MAX];
    uint32_t flags; /* must be 0 */
} ef_runtime_resolution_t;

/* Probes the registered production runtime adapter. Returns EF_NOT_SUPPORTED
 * when no runtime adapter provider is registered (never a permissive default). */
EF_API ef_status_t ef_runtime_probe_capabilities(
    ef_runtime_capabilities_t* out_capabilities
);

/* Validates capability facts and computes `snapshot_key`. Used by probes and
 * by callers constructing snapshots for report/testing. */
EF_API ef_status_t ef_runtime_capabilities_finalize(
    ef_runtime_capabilities_t* capabilities
);

/* Deterministic canonical text serialization of a finalized snapshot.
 * `out_text` must be non-NULL; if `out_capacity` is too small the required
 * length is returned in `out_size` and EF_INVALID_ARGUMENT is returned. */
EF_API ef_status_t ef_runtime_capabilities_serialize(
    const ef_runtime_capabilities_t* capabilities,
    char* out_text,
    size_t out_capacity,
    size_t* out_size
);

/* Staleness compare: out_stale is 1 if snapshot_key or runtime identity
 * (runtime_id/runtime_version/build_id/report_version) differs. */
EF_API ef_status_t ef_runtime_capabilities_is_stale(
    const ef_runtime_capabilities_t* snapshot,
    const ef_runtime_capabilities_t* current,
    uint32_t* out_stale
);

/* Resolves one exact M1 model record against runtime capabilities and the M2
 * trust verdict for that exact manifest digest. No download/install/network
 * side effects. `expected_manifest_digest` is optional (NULL = no prior pin);
 * when supplied and different from the record digest the candidate is rejected
 * with EF_RUNTIME_REASON_DIGEST_CHANGED. `runtime_capabilities` NULL probes the
 * currently registered runtime provider. Missing/untrusted artifacts, stale
 * snapshots, unknown operators/capabilities and adapter/manifest disagreements
 * are explicit reasons; no variant/backend substitution is attempted. */
EF_API ef_status_t ef_runtime_resolve_model(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    const char* expected_manifest_digest,
    const ef_runtime_capabilities_t* runtime_capabilities,
    const ef_trust_verdict_report_t* trust_verdict,
    ef_runtime_resolution_t* out_resolution
);

/* Creates an M0 predictor bound to the exact pinned resolution. Re-verifies the
 * registry record (digest/state/artifact), runtime identity/snapshot freshness,
 * validates and loads the pinned artifact through the registered runtime
 * adapter, verifies the runtime tensor contract matches the manifest contract,
 * then registers a normal ef_predictor_t handle (usable with ef_predictor_* and
 * ef_run_*). Fails closed on any stale/mismatched identity; closes any partial
 * adapter allocation. */
EF_API ef_status_t ef_runtime_predictor_create(
    ef_engine_t* engine,
    ef_model_registry_t* registry,
    const ef_runtime_resolution_t* resolution,
    ef_predictor_t** out_predictor
);

#ifdef __cplusplus
}
#endif

#endif
