#ifndef EDGEFLOW_EF_TRUST_H
#define EDGEFLOW_EF_TRUST_H

#include "ef_export.h"
#include "ef_model.h"
#include "ef_status.h"
#include "ef_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* M2 — Trust and Integrity (ADR-0019).
 *
 * Additive v1 C ABI. Publisher authenticity (Ed25519 signatures over the
 * canonical signed payload), freshness/replay/rollback policy with durable
 * trust state, streaming artifact integrity verification, hardened TAR bundle
 * extraction, and verified import-to-install orchestration.
 *
 * A hash proves bytes match a digest; it does not prove publisher identity.
 * Signatures prove publisher identity for the signed metadata bytes.
 */

#define EF_TRUST_SIGNED_MANIFEST_VERSION 1u
#define EF_TRUST_SIGNATURE_VERSION 1u
#define EF_TRUST_KEY_VERSION 1u
#define EF_TRUST_STORE_CONFIG_VERSION 1u
#define EF_TRUST_VERDICT_VERSION 1u
#define EF_TRUST_STATE_VERSION 1u
#define EF_INTEGRITY_RESULT_VERSION 1u

#define EF_TRUST_PUBLISHER_ID_MAX 64
#define EF_TRUST_KEY_ID_MAX 32
#define EF_TRUST_MAX_SIGNATURES 8
#define EF_TRUST_MAX_KEYS 16
#define EF_TRUST_SIGNATURE_SIZE 64
#define EF_TRUST_PUBLIC_KEY_SIZE 32
#define EF_TRUST_REASON_MAX 160

#define EF_TRUST_KEY_ACTIVE 1
#define EF_TRUST_KEY_REVOKED 2
#define EF_TRUST_RESET_APPROVED 1u

/* Import source flags for ef_model_import_signed. */
#define EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR 1u

/* Hardened uncompressed POSIX ustar TAR bundle limits (ADR-0019). */
#define EF_BUNDLE_MAX_ENTRIES 64u
#define EF_BUNDLE_MAX_ENTRY_BYTES (256ull << 20)
#define EF_BUNDLE_MAX_TOTAL_BYTES (512ull << 20)
#define EF_BUNDLE_MAX_PATH_LENGTH 128u
#define EF_BUNDLE_MAX_DEPTH 8u

typedef int32_t ef_trust_verdict_t;
enum {
    EF_TRUST_VERDICT_TRUSTED = 1,
    EF_TRUST_VERDICT_UNTRUSTED = 2,
    EF_TRUST_VERDICT_MALFORMED = 3,
    EF_TRUST_VERDICT_UNKNOWN_KEY = 4,
    EF_TRUST_VERDICT_REVOKED = 5,
    EF_TRUST_VERDICT_EXPIRED = 6,
    EF_TRUST_VERDICT_NOT_YET_VALID = 7,
    EF_TRUST_VERDICT_THRESHOLD_FAILED = 8,
    EF_TRUST_VERDICT_REPLAY = 9,
    EF_TRUST_VERDICT_CONFLICT = 10,
    EF_TRUST_VERDICT_ROLLBACK_REJECTED = 11,
    EF_TRUST_VERDICT_CLOCK_ROLLBACK = 12,
    EF_TRUST_VERDICT_UNSUPPORTED_ALGORITHM = 13,
    EF_TRUST_VERDICT_POLICY_REJECTED = 14
};

typedef struct ef_trust_signature {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TRUST_SIGNATURE_VERSION */
    char key_id[EF_TRUST_KEY_ID_MAX + 1];
    const char* algorithm; /* must be "ed25519" */
    uint8_t signature[EF_TRUST_SIGNATURE_SIZE];
    uint32_t flags; /* must be 0 */
} ef_trust_signature_t;

/* Signed metadata envelope. The canonical payload is:
 *   edgeflow.signed.manifest.v1
 *   publisher_id=<publisher_id>
 *   metadata_version=<u64>
 *   rollback_epoch=<u64>
 *   issued_at=<i64>
 *   expires_at=<i64>
 *   manifest_sha256=<manifest digest>
 *   <canonical manifest bytes>
 * Each signature is Ed25519 over those exact bytes. */
typedef struct ef_signed_manifest {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TRUST_SIGNED_MANIFEST_VERSION */
    const ef_model_manifest_t* manifest;
    char publisher_id[EF_TRUST_PUBLISHER_ID_MAX + 1];
    uint64_t metadata_version; /* >= 1 */
    uint64_t rollback_epoch;   /* >= 1, security floor (not M1 version) */
    int64_t issued_at_unix;    /* >= 0 */
    int64_t expires_at_unix;   /* > issued_at_unix */
    const ef_trust_signature_t* signatures;
    uint32_t signature_count; /* 1..EF_TRUST_MAX_SIGNATURES */
    uint32_t flags; /* must be 0 */
} ef_signed_manifest_t;

typedef struct ef_trust_key {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TRUST_KEY_VERSION */
    char publisher_id[EF_TRUST_PUBLISHER_ID_MAX + 1];
    char key_id[EF_TRUST_KEY_ID_MAX + 1];
    const char* algorithm; /* must be "ed25519" */
    uint8_t public_key[EF_TRUST_PUBLIC_KEY_SIZE];
    int32_t key_state; /* EF_TRUST_KEY_ACTIVE or EF_TRUST_KEY_REVOKED */
    uint32_t flags; /* must be 0 */
} ef_trust_key_t;

/* Pinned trust roots come from the embedding app (config / update_roots); they
 * are never fetched over the network in this slice. Durable freshness floors
 * live in <storage_root>/trust.meta. */
typedef struct ef_trust_store_config {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TRUST_STORE_CONFIG_VERSION */
    const char* storage_root;
    const ef_trust_key_t* keys;
    uint32_t key_count; /* 1..EF_TRUST_MAX_KEYS */
    uint32_t min_signatures; /* 1..key_count, distinct active keys required */
    int64_t max_clock_skew_seconds; /* >= 0 */
    uint32_t flags; /* must be 0 */
} ef_trust_store_config_t;

typedef struct ef_trust_verdict_report {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TRUST_VERDICT_VERSION */
    ef_trust_verdict_t verdict;
    char publisher_id[EF_TRUST_PUBLISHER_ID_MAX + 1];
    char key_id[EF_TRUST_KEY_ID_MAX + 1];
    char manifest_digest[EF_MODEL_DIGEST_HEX + 1];
    char metadata_digest[EF_MODEL_DIGEST_HEX + 1];
    uint64_t metadata_version;
    uint64_t rollback_epoch;
    int64_t issued_at_unix;
    int64_t expires_at_unix;
    uint32_t valid_signatures;
    uint32_t required_signatures;
    char reason[EF_TRUST_REASON_MAX];
    uint32_t flags;
} ef_trust_verdict_report_t;

typedef struct ef_trust_state {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_TRUST_STATE_VERSION */
    char publisher_id[EF_TRUST_PUBLISHER_ID_MAX + 1];
    uint64_t metadata_version;
    uint64_t rollback_epoch;
    int64_t last_observed_time;
    char metadata_digest[EF_MODEL_DIGEST_HEX + 1];
    uint32_t flags;
} ef_trust_state_t;

typedef struct ef_integrity_result {
    uint32_t struct_size;
    uint32_t struct_version; /* EF_INTEGRITY_RESULT_VERSION */
    uint64_t expected_size;
    uint64_t actual_size;
    char expected_sha256[EF_MODEL_DIGEST_HEX + 1];
    char actual_sha256[EF_MODEL_DIGEST_HEX + 1];
    uint32_t verified; /* 1 = exact size and SHA-256 match */
    uint32_t flags;
} ef_integrity_result_t;

typedef struct ef_trust_store ef_trust_store_t;

/* Writes the exact canonical signed payload bytes that publishers sign.
 * `out_payload` must be non-NULL; returns EF_INVALID_ARGUMENT when the buffer
 * is too small (out_size receives the required length). */
EF_API ef_status_t ef_trust_signed_payload(
    const ef_signed_manifest_t* signed_manifest,
    char* out_payload,
    size_t out_capacity,
    size_t* out_size
);

/* Raw Ed25519 verification primitive for known-answer tests. out_valid is 1
 * only for a valid signature over `message` under `public_key`. */
EF_API ef_status_t ef_trust_verify_ed25519(
    const uint8_t public_key[EF_TRUST_PUBLIC_KEY_SIZE],
    const uint8_t* message,
    size_t message_size,
    const uint8_t signature[EF_TRUST_SIGNATURE_SIZE],
    uint32_t* out_valid
);

EF_API ef_status_t ef_trust_store_create(
    const ef_trust_store_config_t* config,
    ef_trust_store_t** out_store
);

EF_API void ef_trust_store_destroy(
    ef_trust_store_t* store
);

/* Owner-approved trust-root rotation: replaces the in-memory pinned key set
 * and threshold. Revoke old keys by marking them EF_TRUST_KEY_REVOKED. */
EF_API ef_status_t ef_trust_store_update_roots(
    ef_trust_store_t* store,
    const ef_trust_key_t* keys,
    uint32_t key_count,
    uint32_t min_signatures
);

/* Explicit owner recovery: clears durable freshness floors and any corrupt
 * state flag. Requires flags == EF_TRUST_RESET_APPROVED. Roots are preserved. */
EF_API ef_status_t ef_trust_store_reset_state(
    ef_trust_store_t* store,
    uint32_t flags,
    uint64_t* out_prev_metadata_version,
    uint64_t* out_prev_rollback_epoch
);

EF_API ef_status_t ef_trust_store_get_state(
    ef_trust_store_t* store,
    const char* publisher_id,
    ef_trust_state_t* out_state
);

/* Verifies signed metadata against pinned roots and durable freshness policy
 * at `now_unix` (caller-supplied clock for deterministic policy/testing).
 * Returns EF_OK with a structured verdict for well-formed calls; non-TRUSTED
 * verdicts fail closed and never update durable state. */
EF_API ef_status_t ef_trust_verify_manifest(
    ef_trust_store_t* store,
    const ef_signed_manifest_t* signed_manifest,
    int64_t now_unix,
    ef_trust_verdict_report_t* out_verdict
);

/* Streaming (fixed 64 KiB buffer) exact-size + SHA-256 verification.
 * Returns EF_OK with verified = 0/1 for existing files; EF_NOT_FOUND for a
 * missing file; EF_INVALID_ARGUMENT for malformed arguments. */
EF_API ef_status_t ef_integrity_verify_file(
    const char* path,
    uint64_t expected_size,
    const char* expected_sha256,
    ef_integrity_result_t* out_result
);

/* Full verified import-to-install order:
 *   1. signed metadata verification + freshness/rollback policy
 *   2. runtime compatibility precheck (when snapshot != NULL)
 *   3. streaming artifact size/digest verification (or hardened TAR bundle
 *      preflight + extraction for EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR)
 *   4. M1 validation/install/commit
 * Non-trusted verdicts return EF_UNTRUSTED before touching the source path or
 * the registry. Invalid archives return EF_ARCHIVE_REJECTED; digest mismatch
 * returns EF_INTEGRITY; all failures leave the prior active version untouched. */
EF_API ef_status_t ef_model_import_signed(
    ef_model_registry_t* registry,
    ef_trust_store_t* trust_store,
    const ef_signed_manifest_t* signed_manifest,
    const ef_capability_snapshot_t* snapshot,
    const char* source_path,
    uint32_t flags,
    int64_t now_unix,
    ef_trust_verdict_report_t* out_verdict,
    ef_model_record_t* out_record
);

#ifdef __cplusplus
}
#endif

#endif
