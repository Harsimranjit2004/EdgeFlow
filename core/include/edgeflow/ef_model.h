#ifndef EDGEFLOW_EF_MODEL_H
#define EDGEFLOW_EF_MODEL_H

#include "ef_export.h"
#include "ef_status.h"
#include "ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* M1 — Model Management and Local Lifecycle (ADR-0018).
 *
 * Additive v1 C ABI: every symbol is new, nothing in the M0 surface changes.
 * Handles (registry, transfer, lease) are opaque tokens used only as map keys;
 * they are never pointers to C++ objects and are never dereferenced.
 *
 * Ownership: all input pointers and strings are borrowed for the duration of
 * the call; output record structs are caller-owned and copied into. Status
 * codes are the frozen M0 set plus trailing additive codes EF_CONFLICT,
 * EF_PINNED, EF_INTEGRITY, EF_STALE, EF_QUOTA.
 */

#define EF_MODEL_MANIFEST_SCHEMA_VERSION 1u
#define EF_MODEL_MANIFEST_VERSION 1u
#define EF_MODEL_ARTIFACT_VERSION 1u
#define EF_MODEL_TENSOR_CONTRACT_VERSION 1u
#define EF_MODEL_CONSTRAINTS_VERSION 1u
#define EF_MODEL_REGISTRY_CONFIG_VERSION 1u
#define EF_MODEL_RECORD_VERSION 1u
#define EF_MODEL_CAPABILITY_SNAPSHOT_VERSION 1u
#define EF_MODEL_COMPAT_RESULT_VERSION 1u
#define EF_MODEL_TRANSFER_STATUS_VERSION 1u
#define EF_MODEL_CACHE_STATS_VERSION 1u
#define EF_MODEL_RECONCILE_REPORT_VERSION 1u

#define EF_MODEL_ID_MAX 64
#define EF_MODEL_VARIANT_MAX 32
#define EF_MODEL_FORMAT_MAX 16
#define EF_MODEL_TOKEN_MAX 32
#define EF_MODEL_REF_MAX 96
#define EF_MODEL_ARTIFACT_PATH_MAX 96
#define EF_MODEL_DIGEST_HEX 64
#define EF_MODEL_MAX_ARTIFACTS 4
#define EF_MODEL_MAX_REQUIRED_OPS 16
#define EF_MODEL_MAX_SNAPSHOT_FORMATS 8
#define EF_MODEL_MAX_SNAPSHOT_PRECISIONS 8
#define EF_MODEL_MAX_SNAPSHOT_OPS 64
#define EF_MODEL_CAPABILITY_COUNT 32

/* Capability bits a manifest may require. Unknown bits are rejected. */
enum {
    EF_MODEL_CAP_CPU = 1u << 0,
    EF_MODEL_CAP_GPU = 1u << 1,
    EF_MODEL_CAP_NNAPI = 1u << 2,
    EF_MODEL_CAP_COREML = 1u << 3,
    EF_MODEL_CAP_XNNPACK = 1u << 4,
    EF_MODEL_CAP_QNN = 1u << 5,
    EF_MODEL_CAP_VULKAN = 1u << 6,
    EF_MODEL_CAP_FP16 = 1u << 7,
    EF_MODEL_CAP_DYNAMIC_SHAPES = 1u << 8,
    EF_MODEL_CAP_KNOWN_MASK = (1u << 9) - 1u
};

/* Tri-state capability facts. UNKNOWN is never treated as supported. */
typedef int32_t ef_capability_state_t;
enum {
    EF_CAPABILITY_UNKNOWN = 0,
    EF_CAPABILITY_UNSUPPORTED = 1,
    EF_CAPABILITY_SUPPORTED = 2
};

typedef struct ef_model_artifact {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_ARTIFACT_VERSION */
    const char* path;        /* relative, no "..", <= EF_MODEL_ARTIFACT_PATH_MAX */
    uint64_t size_bytes;     /* > 0 */
    char sha256[EF_MODEL_DIGEST_HEX + 1]; /* lowercase hex, NUL-terminated */
    uint32_t flags;          /* must be 0 */
} ef_model_artifact_t;

typedef struct ef_model_tensor_contract {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_TENSOR_CONTRACT_VERSION */
    ef_dtype_t dtype;
    uint32_t rank; /* 1..EF_MAX_TENSOR_RANK */
    uint32_t dimensions[EF_MAX_TENSOR_RANK];
    uint32_t flags; /* must be 0 */
} ef_model_tensor_contract_t;

typedef struct ef_model_constraints {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_CONSTRAINTS_VERSION */
    const char* format;      /* non-empty, e.g. "pte" */
    uint32_t min_abi_version; /* >= 1 */
    uint32_t min_runtime_major;
    uint32_t min_runtime_minor;
    uint32_t min_runtime_patch;
    const char* runtime_id;   /* optional, "" = any */
    const char* required_precision; /* non-empty, e.g. "fp32" */
    const char* required_backend;   /* optional, "" = any */
    const char* required_ops[EF_MODEL_MAX_REQUIRED_OPS];
    uint32_t required_op_count;
    uint64_t required_capabilities; /* bits from EF_MODEL_CAP_* */
    uint32_t flags; /* must be 0 */
} ef_model_constraints_t;

typedef struct ef_model_manifest {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_MANIFEST_VERSION */
    uint32_t schema_version; /* EF_MODEL_MANIFEST_SCHEMA_VERSION */
    const char* model_id;    /* [A-Za-z0-9._-]+ */
    int64_t version;         /* >= 1 */
    const char* variant;     /* [A-Za-z0-9._-]+, variant identity */
    const char* precision;   /* variant identity dimension */
    const char* backend;     /* variant identity dimension, may be "" */
    const char* quality;     /* variant identity dimension, may be "" */
    const char* license;     /* required, e.g. "Apache-2.0" */
    const char* sbom_ref;    /* optional, "" = none */
    const ef_model_artifact_t* artifacts;
    uint32_t artifact_count; /* 1..EF_MODEL_MAX_ARTIFACTS */
    ef_model_tensor_contract_t input;
    ef_model_tensor_contract_t output;
    ef_model_constraints_t constraints;
} ef_model_manifest_t;

typedef struct ef_model_registry_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_REGISTRY_CONFIG_VERSION */
    const char* storage_root; /* required directory (created if missing) */
    uint64_t cache_quota_bytes; /* 0 = unlimited */
    uint32_t flags; /* must be 0 */
} ef_model_registry_config_t;

typedef int32_t ef_model_state_t;
enum {
    EF_MODEL_STATE_REGISTERED = 1,
    EF_MODEL_STATE_DOWNLOADING = 2,
    EF_MODEL_STATE_VALIDATING = 3,
    EF_MODEL_STATE_INSTALLING = 4,
    EF_MODEL_STATE_INSTALLED = 5,
    EF_MODEL_STATE_FAILED = 6,
    EF_MODEL_STATE_QUARANTINED = 7,
    EF_MODEL_STATE_REMOTE_ONLY = 8
};

typedef struct ef_model_record {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_RECORD_VERSION */
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char artifact_sha256[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_bytes;
    uint32_t artifact_count;
    ef_model_state_t state;
    uint32_t active; /* 1 when this record is the active pointer target */
    uint64_t active_generation; /* active pointer generation, 0 if not active */
    char precision[EF_MODEL_TOKEN_MAX + 1];
    char backend[EF_MODEL_TOKEN_MAX + 1];
    char quality[EF_MODEL_TOKEN_MAX + 1];
    uint64_t lru_rank;
    uint32_t flags;
} ef_model_record_t;

typedef struct ef_model_transfer_status {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_TRANSFER_STATUS_VERSION */
    ef_model_state_t state;
    uint64_t bytes_received;
    uint64_t total_bytes;
    uint32_t finished; /* 1 after complete/fail/cancel */
    uint32_t flags;
} ef_model_transfer_status_t;

typedef struct ef_model_cache_stats {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_CACHE_STATS_VERSION */
    uint64_t quota_bytes;
    uint64_t unique_bytes;      /* unique blob bytes referenced by installed records */
    uint64_t evictable_bytes;   /* unique blob bytes reachable only by evictable records */
    uint64_t orphan_blob_bytes; /* files in blobs/ referenced by no record */
    uint64_t total_records;
    uint64_t installed_records;
    uint64_t pinned_records;
    uint64_t evictable_records;
    uint64_t orphan_blobs;
    uint32_t flags;
} ef_model_cache_stats_t;

typedef struct ef_model_reconcile_report {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_RECONCILE_REPORT_VERSION */
    uint32_t transient_recovered;   /* downloading/validating/installing -> failed */
    uint32_t integrity_quarantined; /* installed records whose blob is missing/corrupt */
    uint32_t quarantined_total;
    uint32_t active_pointers_cleared;
    uint32_t orphan_staging_removed;
    uint32_t orphan_blobs_found;
    uint32_t corrupt_metadata; /* registry/meta was corrupt and preserved in quarantine/ */
    uint32_t flags;
} ef_model_reconcile_report_t;

typedef struct ef_capability_snapshot {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_CAPABILITY_SNAPSHOT_VERSION */
    const char* runtime_id;  /* e.g. "executorch", "unknown" */
    uint32_t runtime_abi_version;
    uint32_t runtime_major;
    uint32_t runtime_minor;
    uint32_t runtime_patch;
    const char* source;      /* provenance label, e.g. "executorch-adapter" */
    uint32_t confidence;     /* 0..100 */
    const char* supported_formats[EF_MODEL_MAX_SNAPSHOT_FORMATS];
    uint32_t supported_format_count;
    const char* supported_precisions[EF_MODEL_MAX_SNAPSHOT_PRECISIONS];
    uint32_t supported_precision_count;
    const char* supported_ops[EF_MODEL_MAX_SNAPSHOT_OPS];
    uint32_t supported_op_count;
    /* Indexed by capability bit index (0..31), values EF_CAPABILITY_*. */
    uint8_t capability_state[EF_MODEL_CAPABILITY_COUNT];
    uint32_t has_expected_io; /* 1 = compare expected_input/output contracts */
    ef_model_tensor_contract_t expected_input;
    ef_model_tensor_contract_t expected_output;
    uint32_t flags; /* must be 0 */
} ef_capability_snapshot_t;

typedef int32_t ef_model_verdict_t;
enum {
    EF_MODEL_VERDICT_INCOMPATIBLE = 1,
    EF_MODEL_VERDICT_COMPATIBLE = 2,
    EF_MODEL_VERDICT_PROBE_NEEDED = 3
};

enum {
    EF_MODEL_REASON_OK = 0,
    EF_MODEL_REASON_FORMAT_UNSUPPORTED = 1u << 0,
    EF_MODEL_REASON_RUNTIME_MISMATCH = 1u << 1,
    EF_MODEL_REASON_ABI_MISMATCH = 1u << 2,
    EF_MODEL_REASON_VERSION_TOO_OLD = 1u << 3,
    EF_MODEL_REASON_PRECISION_UNSUPPORTED = 1u << 4,
    EF_MODEL_REASON_OPERATOR_UNSUPPORTED = 1u << 5,
    EF_MODEL_REASON_CAPABILITY_UNSUPPORTED = 1u << 6,
    EF_MODEL_REASON_CAPABILITY_UNKNOWN = 1u << 7,
    EF_MODEL_REASON_IO_MISMATCH = 1u << 8,
    EF_MODEL_REASON_METADATA_CORRUPT = 1u << 9
};

typedef struct ef_model_compatibility_result {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_MODEL_COMPAT_RESULT_VERSION */
    char model_id[EF_MODEL_ID_MAX + 1];
    int64_t version;
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    ef_model_state_t state;
    ef_model_verdict_t verdict;
    uint32_t reasons; /* EF_MODEL_REASON_* bits */
    char detail[160];
    char source[EF_MODEL_TOKEN_MAX + 1];
    uint32_t confidence;
    char precision[EF_MODEL_TOKEN_MAX + 1];
    char backend[EF_MODEL_TOKEN_MAX + 1];
    char quality[EF_MODEL_TOKEN_MAX + 1];
    uint32_t flags;
} ef_model_compatibility_result_t;

/* Opaque token handle types. */
typedef struct ef_model_registry ef_model_registry_t;
typedef struct ef_model_transfer ef_model_transfer_t;
typedef struct ef_model_lease ef_model_lease_t;

/* Canonical manifest digest (SHA-256 hex of the canonical manifest bytes).
 * Equivalent manifests (artifact order, op order, struct padding) yield the
 * same digest. `out_digest_hex` must have at least 65 bytes. */
EF_API ef_status_t ef_model_manifest_digest(
    const ef_model_manifest_t* manifest,
    char* out_digest_hex,
    size_t out_size
);

EF_API ef_status_t ef_model_registry_create(
    const ef_model_registry_config_t* config,
    ef_model_registry_t** out_registry
);

EF_API void ef_model_registry_destroy(
    ef_model_registry_t* registry
);

/* Registers immutable metadata. New key creates REGISTERED. Same key and same
 * canonical digest is idempotent; same key with a different digest yields
 * EF_CONFLICT. Registration never implies installed/validated/ready. */
EF_API ef_status_t ef_model_register(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    ef_model_record_t* out_record
);

/* Records a remote catalogue candidate (state REMOTE_ONLY). Discovery metadata
 * only: nothing is downloaded or installed. */
EF_API ef_status_t ef_model_catalog_discover(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    const char* source_ref,
    ef_model_record_t* out_record
);

EF_API ef_status_t ef_model_lookup(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    ef_model_record_t* out_record
);

/* Stable order: (model_id, version asc, variant). offset/capacity paginate;
 * out_total is the full matching count. */
EF_API ef_status_t ef_model_list(
    ef_model_registry_t* registry,
    uint32_t flags,
    size_t offset,
    ef_model_record_t* out_records,
    size_t capacity,
    size_t* out_total
);

#define EF_MODEL_LIST_INCLUDE_REMOTE_ONLY 1u

/* Local/bundled import. Validates manifest + candidate size/digest/contract,
 * optionally runtime compatibility if `snapshot` is non-NULL, then installs
 * atomically into content-addressed storage. Single-artifact installs are
 * supported; multi-artifact manifest install returns EF_NOT_SUPPORTED. */
EF_API ef_status_t ef_model_import_file(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    const ef_capability_snapshot_t* snapshot,
    const char* source_path,
    ef_model_record_t* out_record
);

/* Delegated transfer integration (platform provider owns network bytes).
 * Duplicate concurrent transfer of the same key returns EF_CONFLICT. */
EF_API ef_status_t ef_model_transfer_begin(
    ef_model_registry_t* registry,
    const ef_model_manifest_t* manifest,
    ef_model_transfer_t** out_transfer,
    ef_model_record_t* out_record
);

EF_API ef_status_t ef_model_transfer_progress(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    uint64_t bytes_received,
    uint64_t total_bytes
);

EF_API ef_status_t ef_model_transfer_status(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    ef_model_transfer_status_t* out_status
);

/* Hands the completed file to the validation/install owner. A late/duplicate
 * completion callback on a finished transfer returns EF_INVALID_STATE. */
EF_API ef_status_t ef_model_transfer_complete(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    const char* staged_path,
    ef_model_record_t* out_record
);

EF_API ef_status_t ef_model_transfer_cancel(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer
);

EF_API ef_status_t ef_model_transfer_fail(
    ef_model_registry_t* registry,
    ef_model_transfer_t* transfer,
    const char* reason
);

EF_API void ef_model_transfer_release(
    ef_model_transfer_t* transfer
);

/* Transactional activation pointer per (model_id, variant). generation names
 * the committed pointer; expected_generation 0 = any, non-zero = must match
 * current generation else EF_STALE. */
EF_API ef_status_t ef_model_activate(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    uint64_t expected_generation,
    uint64_t* out_generation
);

/* Acquires a lease pinned to an exact installed version. version 0 resolves
 * the active pointer at acquisition and pins that exact version. */
EF_API ef_status_t ef_model_acquire_lease(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    ef_model_lease_t** out_lease,
    ef_model_record_t* out_record
);

EF_API void ef_model_lease_release(
    ef_model_lease_t* lease
);

/* Operational rollback: flips the activation pointer to a specific installed
 * version after verification. Not a security anti-rollback floor. */
EF_API ef_status_t ef_model_rollback(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t target_version,
    const char* variant,
    uint64_t expected_generation,
    uint64_t* out_generation
);

/* Removes a record. Pinned (leased) removal returns EF_PINNED; active removal
 * returns EF_INVALID_STATE unless EF_MODEL_REMOVE_ALLOW_DEACTIVATE is set.
 * Shared blob bytes are deleted only when no record references them. */
EF_API ef_status_t ef_model_remove(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    uint32_t flags
);

#define EF_MODEL_REMOVE_ALLOW_DEACTIVATE 1u

EF_API ef_status_t ef_model_cache_stats(
    ef_model_registry_t* registry,
    ef_model_cache_stats_t* out_stats
);

EF_API ef_status_t ef_model_cache_set_quota(
    ef_model_registry_t* registry,
    uint64_t quota_bytes
);

/* Evicts unpinned inactive records (LRU rank ascending, then size descending)
 * until unique installed bytes <= target_max_bytes. If the target cannot be
 * met without touching pinned/active bytes, nothing is evicted and EF_QUOTA
 * is returned. */
EF_API ef_status_t ef_model_cache_evict(
    ef_model_registry_t* registry,
    uint64_t target_max_bytes,
    uint64_t* out_freed_bytes
);

/* Startup/recovery reconciliation of metadata, staging files, referenced blobs
 * and activation pointers. Never silently promotes incomplete candidates. */
EF_API ef_status_t ef_model_registry_reconcile(
    ef_model_registry_t* registry,
    ef_model_reconcile_report_t* out_report
);

EF_API ef_status_t ef_model_check_compatible(
    ef_model_registry_t* registry,
    const char* model_id,
    int64_t version,
    const char* variant,
    const ef_capability_snapshot_t* snapshot,
    ef_model_compatibility_result_t* out_result
);

/* Evaluates every record (variants are separate immutable identities, no
 * silent substitution). Returns EF_OK when capacity >= total, otherwise
 * EF_RESOURCE_EXHAUSTED with out_total set. */
EF_API ef_status_t ef_model_discover_compatible(
    ef_model_registry_t* registry,
    const ef_capability_snapshot_t* snapshot,
    ef_model_compatibility_result_t* out_results,
    size_t capacity,
    size_t* out_total
);

#ifdef __cplusplus
}
#endif

#endif
