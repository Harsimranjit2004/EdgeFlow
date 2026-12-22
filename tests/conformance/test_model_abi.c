/* M1 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Exercises the model lifecycle contract end to end through the approved C ABI:
 * manifest digest + validation, registry/discovery, import/install, validation
 * failures, activation/leases, update/rollback/removal, cache/dedupe/eviction,
 * transfers, reconciliation, compatibility discovery and persistence.
 */
#include <edgeflow/edgeflow.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s (last error: \"%s\")\n", __FILE__,    \
                    __LINE__, #condition, ef_last_error_message());               \
            return __LINE__;                                                      \
        }                                                                         \
    } while (0)

static const char* kPayloadV1 = "edgeflow-model-payload-v1";
static const char* kPayloadV2 = "edgeflow-model-payload-v2";
static const char* kPayloadShared = "edgeflow-model-shared-payload";
static const char* kShaV1 = "9b1b2aea48be20261116fb79ba63e870c6234af354583facf8485a1df2447ed4";
static const char* kShaV2 = "b25e7783da21a231cf91afcecdf0c560b6915c279fc88a23491f6edd7c05c24d";
static const char* kShaShared = "ed2bbd79a165080fcd9baa0224dc763f7772695128af7d97758e6e6ace94a106";

typedef struct {
    char model_id[EF_MODEL_ID_MAX + 1];
    char variant[EF_MODEL_VARIANT_MAX + 1];
    char precision[17];
    char backend[17];
    char quality[17];
    char license[33];
    char format[17];
    char runtime_id[33];
    char required_precision[17];
    char required_backend[17];
    int64_t version;
    const char* ops[4];
    uint32_t op_count;
    uint64_t capabilities;
    char artifact_path[EF_MODEL_ARTIFACT_PATH_MAX + 1];
    char artifact_sha[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_size;
    ef_model_artifact_t artifact;
    ef_model_manifest_t manifest;
} Fixture;

static void fixture_init(Fixture* f, const char* model_id, int64_t version,
                         const char* variant, const char* precision,
                         const char* artifact_path, const char* sha, uint64_t size) {
    memset(f, 0, sizeof *f);
    snprintf(f->model_id, sizeof f->model_id, "%s", model_id);
    snprintf(f->variant, sizeof f->variant, "%s", variant);
    snprintf(f->precision, sizeof f->precision, "%s", precision);
    snprintf(f->backend, sizeof f->backend, "%s", "cpu");
    snprintf(f->quality, sizeof f->quality, "%s", "full");
    snprintf(f->license, sizeof f->license, "%s", "Apache-2.0");
    snprintf(f->format, sizeof f->format, "%s", "pte");
    snprintf(f->runtime_id, sizeof f->runtime_id, "%s", "");
    snprintf(f->required_precision, sizeof f->required_precision, "%s", precision);
    snprintf(f->required_backend, sizeof f->required_backend, "%s", "cpu");
    f->version = version;
    f->ops[0] = "aten::conv2d";
    f->op_count = 1;
    f->capabilities = EF_MODEL_CAP_CPU;
    snprintf(f->artifact_path, sizeof f->artifact_path, "%s", artifact_path);
    snprintf(f->artifact_sha, sizeof f->artifact_sha, "%s", sha);
    f->artifact_size = size;
}

static const ef_model_manifest_t* fixture_build(Fixture* f) {
    memset(&f->artifact, 0, sizeof f->artifact);
    f->artifact.struct_size = sizeof f->artifact;
    f->artifact.struct_version = EF_MODEL_ARTIFACT_VERSION;
    f->artifact.path = f->artifact_path;
    f->artifact.size_bytes = f->artifact_size;
    memcpy(f->artifact.sha256, f->artifact_sha, EF_MODEL_DIGEST_HEX + 1);

    ef_model_manifest_t* m = &f->manifest;
    memset(m, 0, sizeof *m);
    m->struct_size = sizeof *m;
    m->struct_version = EF_MODEL_MANIFEST_VERSION;
    m->schema_version = EF_MODEL_MANIFEST_SCHEMA_VERSION;
    m->model_id = f->model_id;
    m->version = f->version;
    m->variant = f->variant;
    m->precision = f->precision;
    m->backend = f->backend;
    m->quality = f->quality;
    m->license = f->license;
    m->sbom_ref = "";
    m->artifacts = &f->artifact;
    m->artifact_count = 1;
    m->input.struct_size = sizeof m->input;
    m->input.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->input.dtype = EF_DTYPE_FLOAT32;
    m->input.rank = 3;
    m->input.dimensions[0] = 1;
    m->input.dimensions[1] = 3;
    m->input.dimensions[2] = 32;
    m->output.struct_size = sizeof m->output;
    m->output.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->output.dtype = EF_DTYPE_FLOAT32;
    m->output.rank = 2;
    m->output.dimensions[0] = 1;
    m->output.dimensions[1] = 10;
    m->constraints.struct_size = sizeof m->constraints;
    m->constraints.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
    m->constraints.format = f->format;
    m->constraints.min_abi_version = 1;
    m->constraints.min_runtime_major = 1;
    m->constraints.min_runtime_minor = 0;
    m->constraints.min_runtime_patch = 0;
    m->constraints.runtime_id = f->runtime_id;
    m->constraints.required_precision = f->required_precision;
    m->constraints.required_backend = f->required_backend;
    for (uint32_t i = 0; i < f->op_count; ++i) m->constraints.required_ops[i] = f->ops[i];
    m->constraints.required_op_count = f->op_count;
    m->constraints.required_capabilities = f->capabilities;
    return m;
}

static void snapshot_init(ef_capability_snapshot_t* snap) {
    memset(snap, 0, sizeof *snap);
    snap->struct_size = sizeof *snap;
    snap->struct_version = EF_MODEL_CAPABILITY_SNAPSHOT_VERSION;
    snap->runtime_id = "executorch";
    snap->runtime_abi_version = 1;
    snap->runtime_major = 1;
    snap->runtime_minor = 5;
    snap->runtime_patch = 0;
    snap->source = "c11-conformance-snapshot";
    snap->confidence = 95;
    static const char* formats[] = {"pte"};
    static const char* precisions[] = {"fp32"};
    static const char* ops[] = {"aten::conv2d"};
    snap->supported_formats[0] = formats[0];
    snap->supported_format_count = 1;
    snap->supported_precisions[0] = precisions[0];
    snap->supported_precision_count = 1;
    snap->supported_ops[0] = ops[0];
    snap->supported_op_count = 1;
    for (uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        snap->capability_state[i] = EF_CAPABILITY_UNSUPPORTED;
    }
    snap->capability_state[0] = EF_CAPABILITY_SUPPORTED; // CPU
}

static int write_file(const char* path, const char* content) {
    FILE* file = fopen(path, "wb");
    if (!file) return 0;
    const size_t length = strlen(content);
    const int ok = fwrite(content, 1, length, file) == length;
    fclose(file);
    return ok;
}

static void init_record(ef_model_record_t* record) {
    memset(record, 0, sizeof *record);
    record->struct_size = sizeof *record;
    record->struct_version = EF_MODEL_RECORD_VERSION;
}

static void init_result(ef_model_compatibility_result_t* result) {
    memset(result, 0, sizeof *result);
    result->struct_size = sizeof *result;
    result->struct_version = EF_MODEL_COMPAT_RESULT_VERSION;
}

int main(int argc, char** argv) {
    char root[512];
    const char* base = argc > 1 ? argv[1] : "/tmp";
    snprintf(root, sizeof root, "%s/model-abi-XXXXXX", base);
    CHECK(mkdtemp(root) != NULL);

    char source_v1[600], source_v2[600], shared_path[600], bad_path[600];
    snprintf(source_v1, sizeof source_v1, "%s/v1.pte", root);
    snprintf(source_v2, sizeof source_v2, "%s/v2.pte", root);
    snprintf(shared_path, sizeof shared_path, "%s/shared.pte", root);
    snprintf(bad_path, sizeof bad_path, "%s/bad.pte", root);
    CHECK(write_file(source_v1, kPayloadV1));
    CHECK(write_file(source_v2, kPayloadV2));
    CHECK(write_file(shared_path, kPayloadShared));
    CHECK(write_file(bad_path, "tampered-payload"));

    /* Status vocabulary additions + error clearing invariant. */
    CHECK(strcmp(ef_status_string(EF_CONFLICT), "Conflict") == 0);
    CHECK(strcmp(ef_status_string(EF_PINNED), "Pinned") == 0);
    CHECK(strcmp(ef_status_string(EF_INTEGRITY), "Integrity error") == 0);
    CHECK(strcmp(ef_status_string(EF_STALE), "Stale generation") == 0);
    CHECK(strcmp(ef_status_string(EF_QUOTA), "Quota exceeded") == 0);

    Fixture f1;
    fixture_init(&f1, "landmarks", 1, "fp32", "fp32", "model.pte", kShaV1, strlen(kPayloadV1));
    const ef_model_manifest_t* m1 = fixture_build(&f1);
    char digest1[EF_MODEL_DIGEST_HEX + 1];
    char digest_bad[8];
    CHECK(ef_model_manifest_digest(m1, digest_bad, sizeof digest_bad) == EF_INVALID_ARGUMENT);
    CHECK(ef_model_manifest_digest(m1, digest1, sizeof digest1) == EF_OK);
    CHECK(strlen(digest1) == EF_MODEL_DIGEST_HEX);

    /* Manifest validation negatives. */
    Fixture invalid = f1;
    invalid.manifest = f1.manifest;
    Fixture bad_version = f1;
    bad_version.version = 0;
    const ef_model_manifest_t* bad_m = fixture_build(&bad_version);
    char tmp_digest[EF_MODEL_DIGEST_HEX + 1];
    CHECK(ef_model_manifest_digest(bad_m, tmp_digest, sizeof tmp_digest) == EF_INVALID_ARGUMENT);
    Fixture bad_schema = f1;
    const ef_model_manifest_t* m_bad_schema = fixture_build(&bad_schema);
    bad_schema.manifest.schema_version = 2;
    CHECK(ef_model_manifest_digest(m_bad_schema, tmp_digest, sizeof tmp_digest) == EF_NOT_SUPPORTED);
    Fixture bad_sha = f1;
    const ef_model_manifest_t* m_bad_sha = fixture_build(&bad_sha);
    bad_sha.artifact.sha256[3] = 'Z';
    CHECK(ef_model_manifest_digest(m_bad_sha, tmp_digest, sizeof tmp_digest) == EF_INVALID_ARGUMENT);
    Fixture bad_dims = f1;
    const ef_model_manifest_t* m_bad_dims = fixture_build(&bad_dims);
    bad_dims.manifest.input.rank = 0;
    CHECK(ef_model_manifest_digest(m_bad_dims, tmp_digest, sizeof tmp_digest) == EF_INVALID_ARGUMENT);
    (void)invalid;

    /* Registry create + invalid config/handles. */
    ef_model_registry_t* registry = NULL;
    ef_model_registry_config_t config = {sizeof config, EF_MODEL_REGISTRY_CONFIG_VERSION, root, 0, 0};
    CHECK(ef_model_registry_create(&config, &registry) == EF_OK);
    CHECK(registry != NULL);
    CHECK(ef_model_registry_create(NULL, &registry) == EF_INVALID_ARGUMENT);
    CHECK(ef_model_registry_create(&config, NULL) == EF_INVALID_ARGUMENT);
    ef_model_registry_config_t bad_config = config;
    bad_config.flags = 1;
    CHECK(ef_model_registry_create(&bad_config, &registry) == EF_INVALID_ARGUMENT);
    CHECK(ef_model_registry_create(&config, &registry) == EF_OK); /* out reset + valid */

    /* Registration: register vs installed distinction, idempotency, conflict. */
    ef_model_record_t record;
    init_record(&record);
    CHECK(ef_model_register(registry, m1, &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_REGISTERED);
    CHECK(strcmp(record.model_id, "landmarks") == 0);
    CHECK(record.version == 1);
    CHECK(strcmp(record.manifest_digest, digest1) == 0);
    CHECK(record.active_generation == 0);
    CHECK(strcmp(ef_last_error_message(), "") == 0);

    ef_model_record_t again;
    init_record(&again);
    CHECK(ef_model_register(registry, m1, &again) == EF_OK);
    CHECK(again.state == EF_MODEL_STATE_REGISTERED);
    CHECK(strcmp(again.manifest_digest, digest1) == 0);
    CHECK(again.lru_rank == record.lru_rank); /* idempotent, no new record */

    Fixture conflict = f1;
    conflict.precision[0] = 'f';
    conflict.precision[1] = 'p';
    conflict.precision[2] = '1';
    conflict.precision[3] = '6';
    const ef_model_manifest_t* m_conflict = fixture_build(&conflict);
    CHECK(ef_model_register(registry, m_conflict, &again) == EF_CONFLICT);

    /* Remote-only catalogue discovery never implies installed. */
    Fixture f4;
    fixture_init(&f4, "landmarks", 4, "fp32", "fp32", "model.pte", kShaV2, strlen(kPayloadV2));
    const ef_model_manifest_t* m4 = fixture_build(&f4);
    init_record(&record);
    CHECK(ef_model_catalog_discover(registry, m4, NULL, &record) == EF_INVALID_ARGUMENT);
    CHECK(ef_model_catalog_discover(registry, m4, "https://example.invalid/models/v4", &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_REMOTE_ONLY);

    /* Listing + ordering + pagination. */
    ef_model_record_t records[8];
    size_t total = 99;
    for (size_t i = 0; i < 8; ++i) init_record(&records[i]);
    CHECK(ef_model_list(registry, 0, 0, records, 8, &total) == EF_OK);
    CHECK(total == 1);
    for (size_t i = 0; i < 8; ++i) init_record(&records[i]);
    CHECK(ef_model_list(registry, EF_MODEL_LIST_INCLUDE_REMOTE_ONLY, 0, records, 8, &total) == EF_OK);
    CHECK(total == 2);
    CHECK(records[0].version == 1 && records[1].version == 4);
    CHECK(records[0].state == EF_MODEL_STATE_REGISTERED);
    CHECK(records[1].state == EF_MODEL_STATE_REMOTE_ONLY);
    CHECK(ef_model_list(registry, 0, 0, NULL, 0, &total) == EF_OK && total == 1);
    CHECK(ef_model_list(registry, 0, 0, NULL, 4, &total) == EF_INVALID_ARGUMENT);
    CHECK(ef_model_list(registry, 99, 0, records, 8, &total) == EF_INVALID_ARGUMENT);

    /* Registered-only record cannot be leased/activated. */
    ef_model_lease_t* lease = NULL;
    uint64_t generation = 0;
    CHECK(ef_model_acquire_lease(registry, "landmarks", 0, "fp32", &lease, &record) == EF_NOT_FOUND);
    CHECK(ef_model_activate(registry, "landmarks", 1, "fp32", 0, &generation) == EF_INVALID_STATE);
    CHECK(ef_model_activate(registry, "landmarks", 1, "fp32", 0, NULL) == EF_INVALID_ARGUMENT);

    /* Import: validation failures are structured and do not install. */
    ef_capability_snapshot_t snap;
    snapshot_init(&snap);
    Fixture f_bad;
    fixture_init(&f_bad, "landmarks", 2, "fp32", "fp32", "bad.pte", kShaV2, strlen(kPayloadV2));
    const ef_model_manifest_t* m_bad = fixture_build(&f_bad);
    init_record(&record);
    CHECK(ef_model_import_file(registry, m_bad, NULL, bad_path, &record) == EF_INTEGRITY);
    init_record(&record);
    CHECK(ef_model_import_file(registry, m_bad, NULL, source_v2, &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_INSTALLED);
    CHECK(strcmp(record.artifact_sha256, kShaV2) == 0);

    /* Compatibility rejection on import with non-compatible snapshot. */
    ef_capability_snapshot_t bad_snap = snap;
    bad_snap.supported_formats[0] = "onnx";
    Fixture f5;
    fixture_init(&f5, "landmarks", 5, "fp32", "fp32", "m5.pte", kShaV1, strlen(kPayloadV1));
    const ef_model_manifest_t* m5 = fixture_build(&f5);
    init_record(&record);
    CHECK(ef_model_import_file(registry, m5, &bad_snap, source_v1, &record) == EF_NOT_SUPPORTED);
    init_record(&record);
    CHECK(ef_model_import_file(registry, m5, &snap, source_v1, &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_INSTALLED);

    /* Install v1 too. */
    init_record(&record);
    CHECK(ef_model_import_file(registry, m1, NULL, source_v1, &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_INSTALLED);

    /* Activation + idempotency + stale generation. */
    CHECK(ef_model_activate(registry, "landmarks", 1, "fp32", 0, &generation) == EF_OK);
    CHECK(generation == 1);
    CHECK(ef_model_activate(registry, "landmarks", 1, "fp32", 0, &generation) == EF_OK);
    CHECK(generation == 1);
    uint64_t stale_gen = 0;
    CHECK(ef_model_activate(registry, "landmarks", 2, "fp32", 5, &stale_gen) == EF_STALE);
    CHECK(ef_model_activate(registry, "landmarks", 2, "fp32", 1, &generation) == EF_OK);
    CHECK(generation == 2);

    /* Lease active resolves version 2; update v2 -> activate works with old lease pinned. */
    init_record(&record);
    CHECK(ef_model_acquire_lease(registry, "landmarks", 0, "fp32", &lease, &record) == EF_OK);
    CHECK(lease != NULL);
    CHECK(record.version == 2);
    CHECK(record.active == 1 && record.active_generation == 2);

    /* Pinned v2 cannot be removed while leased; old v1 is inactive, removable. */
    CHECK(ef_model_remove(registry, "landmarks", 2, "fp32", 0) == EF_PINNED);
    CHECK(ef_model_remove(registry, "landmarks", 1, "fp32", 0) == EF_OK);
    init_record(&record);
    CHECK(ef_model_lookup(registry, "landmarks", 1, "fp32", &record) == EF_NOT_FOUND);

    /* Operational rollback: re-install v1-like version? v5 shares v1 bytes; activate v5 then rollback to v2. */
    CHECK(ef_model_activate(registry, "landmarks", 5, "fp32", 0, &generation) == EF_OK);
    CHECK(ef_model_rollback(registry, "landmarks", 2, "fp32", 0, &generation) == EF_OK);
    CHECK(ef_model_rollback(registry, "landmarks", 42, "fp32", 0, &generation) == EF_NOT_FOUND);

    /* Pinned removal: acquire lease on v5, make it inactive? v5 is inactive now; lease it. */
    ef_model_lease_t* lease5 = NULL;
    init_record(&record);
    CHECK(ef_model_acquire_lease(registry, "landmarks", 5, "fp32", &lease5, &record) == EF_OK);
    CHECK(ef_model_remove(registry, "landmarks", 5, "fp32", 0) == EF_PINNED);
    ef_model_lease_release(lease5);
    ef_model_lease_release(lease5); /* stale token must not crash or corrupt error state */
    CHECK(ef_model_remove(registry, "landmarks", 5, "fp32", 0) == EF_OK);

    /* Transfer integration: begin, duplicate, progress, complete, duplicate callback. */
    Fixture f6;
    fixture_init(&f6, "landmarks", 6, "fp32", "fp32", "m6.pte", kShaShared, strlen(kPayloadShared));
    const ef_model_manifest_t* m6 = fixture_build(&f6);
    ef_model_transfer_t* transfer = NULL;
    init_record(&record);
    CHECK(ef_model_transfer_begin(registry, m6, &transfer, &record) == EF_OK);
    CHECK(transfer != NULL);
    CHECK(record.state == EF_MODEL_STATE_DOWNLOADING);
    ef_model_transfer_t* duplicate = NULL;
    CHECK(ef_model_transfer_begin(registry, m6, &duplicate, &record) == EF_CONFLICT);
    CHECK(duplicate == NULL);
    CHECK(ef_model_transfer_progress(registry, transfer, 7, strlen(kPayloadShared)) == EF_OK);
    CHECK(ef_model_transfer_progress(registry, transfer, 9999, strlen(kPayloadShared)) == EF_INVALID_ARGUMENT);
    ef_model_transfer_status_t transfer_status;
    memset(&transfer_status, 0, sizeof transfer_status);
    transfer_status.struct_size = sizeof transfer_status;
    transfer_status.struct_version = EF_MODEL_TRANSFER_STATUS_VERSION;
    CHECK(ef_model_transfer_status(registry, transfer, &transfer_status) == EF_OK);
    CHECK(transfer_status.bytes_received == 7);
    CHECK(transfer_status.total_bytes == strlen(kPayloadShared));
    CHECK(transfer_status.finished == 0);
    init_record(&record);
    CHECK(ef_model_transfer_complete(registry, transfer, shared_path, &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_INSTALLED);
    init_record(&record);
    CHECK(ef_model_transfer_complete(registry, transfer, shared_path, &record) == EF_INVALID_STATE);
    CHECK(ef_model_transfer_progress(registry, transfer, 1, strlen(kPayloadShared)) == EF_INVALID_STATE);
    ef_model_transfer_release(transfer);
    ef_model_transfer_release(transfer);

    /* Transfer cancel/fail. */
    Fixture f7;
    fixture_init(&f7, "landmarks", 7, "fp32", "fp32", "m7.pte", kShaV1, strlen(kPayloadV1));
    const ef_model_manifest_t* m7 = fixture_build(&f7);
    ef_model_transfer_t* t7 = NULL;
    init_record(&record);
    CHECK(ef_model_transfer_begin(registry, m7, &t7, &record) == EF_OK);
    CHECK(ef_model_transfer_cancel(registry, t7) == EF_OK);
    CHECK(ef_model_transfer_cancel(registry, t7) == EF_INVALID_STATE);
    init_record(&record);
    CHECK(ef_model_lookup(registry, "landmarks", 7, "fp32", &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_REGISTERED);
    ef_model_transfer_release(t7);
    ef_model_transfer_t* t7b = NULL;
    init_record(&record);
    CHECK(ef_model_transfer_begin(registry, m7, &t7b, &record) == EF_OK);
    CHECK(ef_model_transfer_fail(registry, t7b, "network lost") == EF_OK);
    CHECK(ef_model_transfer_fail(registry, t7b, "network lost") == EF_INVALID_STATE);
    ef_model_transfer_release(t7b);
    init_record(&record);
    CHECK(ef_model_lookup(registry, "landmarks", 7, "fp32", &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_FAILED);

    /* Cache stats: dedupe shared blob between v5 and v6 installs. */
    ef_model_cache_stats_t stats;
    memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_MODEL_CACHE_STATS_VERSION;
    CHECK(ef_model_cache_stats(registry, &stats) == EF_OK);
    CHECK(stats.unique_bytes == strlen(kPayloadV2) + strlen(kPayloadShared));
    CHECK(stats.installed_records == 2); /* v2 + v6 */
    CHECK(stats.pinned_records >= 1);    /* active v2 is leased */

    /* Quota rejection + eviction protection (active/leased bytes cannot be evicted). */
    CHECK(ef_model_cache_set_quota(registry, 1) == EF_OK);
    uint64_t freed = 0;
    CHECK(ef_model_cache_evict(registry, 0, &freed) == EF_QUOTA);
    CHECK(freed == 0);
    CHECK(ef_model_cache_set_quota(registry, 0) == EF_OK);
    /* Release active lease and deactivate active version, then eviction succeeds. */
    ef_model_lease_release(lease);
    CHECK(ef_model_remove(registry, "landmarks", 2, "fp32", 0) == EF_INVALID_STATE);
    CHECK(ef_model_remove(registry, "landmarks", 2, "fp32", EF_MODEL_REMOVE_ALLOW_DEACTIVATE) == EF_OK);
    CHECK(ef_model_cache_evict(registry, 0, &freed) == EF_OK);
    CHECK(freed > 0);

    /* Compatibility discovery across variants; no silent substitution. */
    Fixture v_fp32, v_int8;
    fixture_init(&v_fp32, "variant", 1, "fp32", "fp32", "vf.pte", kShaV1, strlen(kPayloadV1));
    const ef_model_manifest_t* mv_fp32 = fixture_build(&v_fp32);
    fixture_init(&v_int8, "variant", 1, "int8", "int8", "vi.pte", kShaV1, strlen(kPayloadV1));
    const ef_model_manifest_t* mv_int8 = fixture_build(&v_int8);
    init_record(&record);
    CHECK(ef_model_register(registry, mv_fp32, &record) == EF_OK);
    init_record(&record);
    CHECK(ef_model_register(registry, mv_int8, &record) == EF_OK);

    ef_model_compatibility_result_t result;
    init_result(&result);
    CHECK(ef_model_check_compatible(registry, "landmarks", 7, "fp32", &snap, &result) == EF_OK);
    CHECK(result.verdict == EF_MODEL_VERDICT_COMPATIBLE);
    CHECK(result.reasons == EF_MODEL_REASON_OK);
    CHECK(strcmp(result.source, "c11-conformance-snapshot") == 0);
    CHECK(result.confidence == 95);

    ef_capability_snapshot_t gpu_unknown = snap;
    gpu_unknown.capability_state[1] = EF_CAPABILITY_UNKNOWN;
    Fixture gpu_req;
    fixture_init(&gpu_req, "gpu-model", 1, "fp32", "fp32", "g.pte", kShaV1, strlen(kPayloadV1));
    gpu_req.capabilities = EF_MODEL_CAP_CPU | EF_MODEL_CAP_GPU;
    const ef_model_manifest_t* m_gpu = fixture_build(&gpu_req);
    init_record(&record);
    CHECK(ef_model_register(registry, m_gpu, &record) == EF_OK);
    init_result(&result);
    CHECK(ef_model_check_compatible(registry, "gpu-model", 1, "fp32", &gpu_unknown, &result) == EF_OK);
    CHECK(result.verdict == EF_MODEL_VERDICT_PROBE_NEEDED);
    CHECK((result.reasons & EF_MODEL_REASON_CAPABILITY_UNKNOWN) != 0);

    ef_capability_snapshot_t gpu_unsupported = snap;
    gpu_unsupported.capability_state[1] = EF_CAPABILITY_UNSUPPORTED;
    init_result(&result);
    CHECK(ef_model_check_compatible(registry, "gpu-model", 1, "fp32", &gpu_unsupported, &result) == EF_OK);
    CHECK(result.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);

    ef_capability_snapshot_t missing_op = snap;
    missing_op.supported_ops[0] = "aten::other";
    init_result(&result);
    CHECK(ef_model_check_compatible(registry, "variant", 1, "fp32", &missing_op, &result) == EF_OK);
    CHECK((result.reasons & EF_MODEL_REASON_OPERATOR_UNSUPPORTED) != 0);

    ef_capability_snapshot_t expected_io = snap;
    expected_io.has_expected_io = 1;
    expected_io.expected_input.struct_size = sizeof expected_io.expected_input;
    expected_io.expected_input.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    expected_io.expected_input.dtype = EF_DTYPE_FLOAT32;
    expected_io.expected_input.rank = 3;
    expected_io.expected_input.dimensions[0] = 1;
    expected_io.expected_input.dimensions[1] = 3;
    expected_io.expected_input.dimensions[2] = 64;
    expected_io.expected_output.struct_size = sizeof expected_io.expected_output;
    expected_io.expected_output.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    expected_io.expected_output.dtype = EF_DTYPE_FLOAT32;
    expected_io.expected_output.rank = 2;
    expected_io.expected_output.dimensions[0] = 1;
    expected_io.expected_output.dimensions[1] = 10;
    init_result(&result);
    CHECK(ef_model_check_compatible(registry, "landmarks", 7, "fp32", &expected_io, &result) == EF_OK);
    CHECK((result.reasons & EF_MODEL_REASON_IO_MISMATCH) != 0);

    /* Capacity too small: partial + EF_RESOURCE_EXHAUSTED + full total. */
    ef_model_compatibility_result_t many[16];
    for (size_t i = 0; i < 16; ++i) init_result(&many[i]);
    size_t discovered = 0;
    CHECK(ef_model_discover_compatible(registry, &snap, many, 2, &discovered) == EF_RESOURCE_EXHAUSTED);
    CHECK(discovered >= 4);
    for (size_t i = 0; i < 16; ++i) init_result(&many[i]);
    CHECK(ef_model_discover_compatible(registry, &snap, many, 16, &discovered) == EF_OK);
    int saw_fp32 = 0, saw_int8 = 0;
    for (size_t i = 0; i < discovered && i < 16; ++i) {
        if (strcmp(many[i].model_id, "variant") == 0 && strcmp(many[i].variant, "fp32") == 0) {
            CHECK(many[i].verdict == EF_MODEL_VERDICT_COMPATIBLE);
            saw_fp32 = 1;
        }
        if (strcmp(many[i].model_id, "variant") == 0 && strcmp(many[i].variant, "int8") == 0) {
            CHECK(many[i].verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
            CHECK((many[i].reasons & EF_MODEL_REASON_PRECISION_UNSUPPORTED) != 0);
            saw_int8 = 1;
        }
    }
    CHECK(saw_fp32 && saw_int8);

    /* Reconcile report structure. */
    ef_model_reconcile_report_t report;
    memset(&report, 0, sizeof report);
    report.struct_size = sizeof report;
    report.struct_version = EF_MODEL_RECONCILE_REPORT_VERSION;
    CHECK(ef_model_registry_reconcile(registry, &report) == EF_OK);
    CHECK(report.transient_recovered == 0);

    /* Persistence across registry reopen. */
    ef_model_registry_destroy(registry);
    registry = NULL;
    CHECK(ef_model_registry_create(&config, &registry) == EF_OK);
    init_record(&record);
    CHECK(ef_model_lookup(registry, "variant", 1, "fp32", &record) == EF_OK);
    CHECK(record.state == EF_MODEL_STATE_REGISTERED);
    init_record(&record);
    CHECK(ef_model_lookup(registry, "gpu-model", 1, "fp32", &record) == EF_OK);

    /* Invalid handles and malformed outputs. */
    CHECK(ef_model_lookup(NULL, "x", 1, "fp32", &record) == EF_INVALID_HANDLE);
    CHECK(ef_model_lookup((ef_model_registry_t*)(uintptr_t)0xdeadbeef, "x", 1, "fp32", &record) ==
          EF_INVALID_HANDLE);
    ef_model_registry_t* stale_registry = registry;
    ef_model_registry_destroy(registry);
    CHECK(ef_model_lookup(stale_registry, "x", 1, "fp32", &record) == EF_INVALID_HANDLE);
    ef_model_registry_destroy(NULL); // no-op
    ef_model_lease_release(NULL);
    ef_model_transfer_release(NULL);

    printf("MODEL ABI OK: manifest=%s\n", digest1);
    printf("MODEL ABI OK: register/install/activate/lease/rollback/remove/cache/transfer/compat/reconcile passed\n");
    return 0;
}
