/* M4 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Exercises session manager config validation, single-flight/pooled open,
 * exact key reuse/distinct keys, lease lifecycles, execution through the real
 * ExecuTorch adapter via session keys, close/drain, shutdown, explicit
 * quarantine + recovery, accounted memory budget/pressure, exact version
 * pinning across an M1 activation change, stale/argument errors and explicit
 * runtime-unavailable outcomes. Prints M4_CASE/M4_METRIC lines for
 * scripts/run_m4_session_gate.py.
 */
#include <edgeflow/edgeflow.h>
#include "fixtures/m3_runtime_fixtures.h"
#include "fixtures/m4_session_fixtures.h"

#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s (last error: \"%s\")\n", __FILE__,    \
                    __LINE__, #condition, ef_last_error_message());               \
            return 1;                                                             \
        }                                                                         \
    } while (0)

#define PASS_CASE(name) printf("M4_CASE %s PASS\n", name)

#define M4_ATOL 1e-5
#define M4_RTOL 1e-4

extern int ef_test_register_runtime_provider(void);
extern int ef_test_clear_runtime_provider(void);

static unsigned char* read_file(const char* path, size_t expected) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) return NULL;
    unsigned char* data = (unsigned char*)malloc(expected);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }
    const size_t got = fread(data, 1, expected, file);
    fclose(file);
    if (got != expected) {
        free(data);
        return NULL;
    }
    return data;
}

static int compare_output(const float* actual, const float* expected, size_t count,
                          double* max_error) {
    int all_ok = 1;
    double worst = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double reference = (double)expected[i];
        const double diff = fabs((double)actual[i] - reference);
        const double allowed = M4_ATOL + M4_RTOL * fabs(reference);
        if (diff > worst) worst = diff;
        if (diff > allowed) all_ok = 0;
    }
    *max_error = worst;
    return all_ok;
}

/* ---- manifest + signed session fixtures ---- */
typedef struct {
    char model_id[65];
    char variant[33];
    char precision[17];
    char backend[17];
    char quality[17];
    char license[33];
    char format[17];
    char runtime_id[33];
    char required_precision[17];
    char required_backend[17];
    uint64_t capabilities;
    char artifact_path[EF_MODEL_ARTIFACT_PATH_MAX + 1];
    char artifact_sha[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_size;
    ef_model_artifact_t artifact;
    ef_model_manifest_t manifest;
} ManifestHold;

static void manifest_hold_init(ManifestHold* h, const char* model_id, int64_t version) {
    memset(h, 0, sizeof *h);
    snprintf(h->model_id, sizeof h->model_id, "%s", model_id);
    snprintf(h->variant, sizeof h->variant, "%s", "fp32");
    snprintf(h->precision, sizeof h->precision, "%s", "fp32");
    snprintf(h->backend, sizeof h->backend, "%s", "cpu");
    snprintf(h->quality, sizeof h->quality, "%s", "full");
    snprintf(h->license, sizeof h->license, "%s", "Apache-2.0");
    snprintf(h->format, sizeof h->format, "%s", "pte");
    snprintf(h->runtime_id, sizeof h->runtime_id, "%s", "");
    snprintf(h->required_precision, sizeof h->required_precision, "%s", "fp32");
    snprintf(h->required_backend, sizeof h->required_backend, "%s", "cpu");
    h->capabilities = EF_MODEL_CAP_CPU;
    snprintf(h->artifact_path, sizeof h->artifact_path, "%s", M3_TINYCNN_PATH);
    snprintf(h->artifact_sha, sizeof h->artifact_sha, "%s", M3_TINYCNN_SHA);
    h->artifact_size = M3_TINYCNN_SIZE;

    memset(&h->artifact, 0, sizeof h->artifact);
    h->artifact.struct_size = sizeof h->artifact;
    h->artifact.struct_version = EF_MODEL_ARTIFACT_VERSION;
    h->artifact.path = h->artifact_path;
    h->artifact.size_bytes = h->artifact_size;
    memcpy(h->artifact.sha256, h->artifact_sha, EF_MODEL_DIGEST_HEX + 1);

    ef_model_manifest_t* m = &h->manifest;
    memset(m, 0, sizeof *m);
    m->struct_size = sizeof *m;
    m->struct_version = EF_MODEL_MANIFEST_VERSION;
    m->schema_version = EF_MODEL_MANIFEST_SCHEMA_VERSION;
    m->model_id = h->model_id;
    m->version = version;
    m->variant = h->variant;
    m->precision = h->precision;
    m->backend = h->backend;
    m->quality = h->quality;
    m->license = h->license;
    m->sbom_ref = "";
    m->artifacts = &h->artifact;
    m->artifact_count = 1;
    m->input.struct_size = sizeof m->input;
    m->input.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->input.dtype = EF_DTYPE_FLOAT32;
    m->input.rank = 4;
    m->input.dimensions[0] = 1;
    m->input.dimensions[1] = 3;
    m->input.dimensions[2] = 32;
    m->input.dimensions[3] = 32;
    m->output.struct_size = sizeof m->output;
    m->output.struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
    m->output.dtype = EF_DTYPE_FLOAT32;
    m->output.rank = 2;
    m->output.dimensions[0] = 1;
    m->output.dimensions[1] = 10;
    m->constraints.struct_size = sizeof m->constraints;
    m->constraints.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
    m->constraints.format = h->format;
    m->constraints.min_abi_version = 1;
    m->constraints.min_runtime_major = 1;
    m->constraints.min_runtime_minor = 0;
    m->constraints.min_runtime_patch = 0;
    m->constraints.runtime_id = h->runtime_id;
    m->constraints.required_precision = h->required_precision;
    m->constraints.required_backend = h->required_backend;
    m->constraints.required_op_count = 0;
    m->constraints.required_capabilities = h->capabilities;
}

typedef struct {
    ManifestHold manifest;
    ef_trust_signature_t signature;
    ef_signed_manifest_t signed_manifest;
} SignedHold;

static void signed_hold_init_v1(SignedHold* hold, const M3RuntimeCase* fixture) {
    memset(hold, 0, sizeof *hold);
    manifest_hold_init(&hold->manifest, fixture->model_id, 1);
    hold->signature.struct_size = sizeof hold->signature;
    hold->signature.struct_version = EF_TRUST_SIGNATURE_VERSION;
    snprintf(hold->signature.key_id, sizeof hold->signature.key_id, "%s", "key-a");
    hold->signature.algorithm = "ed25519";
    memcpy(hold->signature.signature, fixture->signature, 64);
    ef_signed_manifest_t* sm = &hold->signed_manifest;
    sm->struct_size = sizeof *sm;
    sm->struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
    sm->manifest = &hold->manifest.manifest;
    snprintf(sm->publisher_id, sizeof sm->publisher_id, "%s", fixture->publisher_id);
    sm->metadata_version = fixture->metadata_version;
    sm->rollback_epoch = fixture->rollback_epoch;
    sm->issued_at_unix = fixture->issued_at;
    sm->expires_at_unix = fixture->expires_at;
    sm->signatures = &hold->signature;
    sm->signature_count = 1;
}

static void signed_hold_init_v2(SignedHold* hold) {
    memset(hold, 0, sizeof *hold);
    manifest_hold_init(&hold->manifest, M4_V2_MODEL_ID, M4_V2_VERSION);
    hold->signature.struct_size = sizeof hold->signature;
    hold->signature.struct_version = EF_TRUST_SIGNATURE_VERSION;
    snprintf(hold->signature.key_id, sizeof hold->signature.key_id, "%s", "key-a");
    hold->signature.algorithm = "ed25519";
    memcpy(hold->signature.signature, M4_V2_SIGNATURE, 64);
    ef_signed_manifest_t* sm = &hold->signed_manifest;
    sm->struct_size = sizeof *sm;
    sm->struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
    sm->manifest = &hold->manifest.manifest;
    snprintf(sm->publisher_id, sizeof sm->publisher_id, "%s", M4_V2_PUBLISHER_ID);
    sm->metadata_version = M4_V2_METADATA_VERSION;
    sm->rollback_epoch = M4_V2_ROLLBACK_EPOCH;
    sm->issued_at_unix = M4_V2_ISSUED_AT;
    sm->expires_at_unix = M4_V2_EXPIRES_AT;
    sm->signatures = &hold->signature;
    sm->signature_count = 1;
}

static const M3RuntimeCase* find_v1_case(void) {
    for (unsigned i = 0; i < M3_RUNTIME_CASE_COUNT; ++i) {
        if (strcmp(M3_RUNTIME_CASES[i].name, "TINYCNN_VALID") == 0) return &M3_RUNTIME_CASES[i];
    }
    return NULL;
}

static ef_trust_store_t* make_store(const char* root, const char* publisher,
                                    const unsigned char pub[32]) {
    ef_trust_key_t key;
    memset(&key, 0, sizeof key);
    key.struct_size = sizeof key;
    key.struct_version = EF_TRUST_KEY_VERSION;
    snprintf(key.publisher_id, sizeof key.publisher_id, "%s", publisher);
    snprintf(key.key_id, sizeof key.key_id, "%s", "key-a");
    key.algorithm = "ed25519";
    memcpy(key.public_key, pub, 32);
    key.key_state = EF_TRUST_KEY_ACTIVE;
    ef_trust_store_config_t config;
    memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
    config.storage_root = root;
    config.keys = &key;
    config.key_count = 1;
    config.min_signatures = 1;
    config.max_clock_skew_seconds = 300;
    ef_trust_store_t* store = NULL;
    if (ef_trust_store_create(&config, &store) != EF_OK) return NULL;
    return store;
}

static void options_init(ef_session_open_options_t* o, const char* execution_config) {
    memset(o, 0, sizeof *o);
    o->struct_size = sizeof *o;
    o->struct_version = EF_SESSION_OPEN_OPTIONS_VERSION;
    o->device_platform = "host-macos-arm64";
    o->execution_config = execution_config;
    o->precision = "fp32";
    o->backend = "cpu";
}

static void manager_config_init(ef_session_manager_config_t* c, ef_model_registry_t* registry,
                                uint32_t max_sessions, uint32_t max_leases,
                                uint32_t max_concurrent, uint32_t threshold,
                                uint64_t budget, uint64_t safety, uint64_t model,
                                uint64_t runtime, uint64_t working) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_SESSION_MANAGER_CONFIG_VERSION;
    c->registry = registry;
    c->max_sessions = max_sessions;
    c->max_active_leases_per_session = max_leases;
    c->max_concurrent_executions = max_concurrent;
    c->quarantine_failure_threshold = threshold;
    c->memory_budget_bytes = budget;
    c->safety_reserve_bytes = safety;
    c->model_residency_estimate_bytes = model;
    c->runtime_overhead_estimate_bytes = runtime;
    c->working_set_estimate_bytes = working;
}

static ef_session_manager_stats_t get_stats(const ef_session_manager_t* manager) {
    ef_session_manager_stats_t stats;
    memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SESSION_MANAGER_STATS_VERSION;
    if (ef_session_manager_get_stats(manager, &stats) != EF_OK) {
        stats.flags = 0xffffffffu;
    }
    return stats;
}

static ef_session_info_t get_info(const ef_session_t* session) {
    ef_session_info_t info;
    memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    info.struct_version = EF_SESSION_INFO_VERSION;
    if (ef_session_get_info(session, &info) != EF_OK) {
        info.flags = 0xffffffffu;
    }
    return info;
}

static ef_tensor_desc_t make_input(const unsigned char* data, size_t bytes) {
    ef_tensor_desc_t input;
    memset(&input, 0, sizeof input);
    input.struct_size = sizeof input;
    input.struct_version = EF_TENSOR_DESC_VERSION;
    input.dtype = EF_DTYPE_FLOAT32;
    input.rank = 4;
    input.shape[0] = 1;
    input.shape[1] = 3;
    input.shape[2] = 32;
    input.shape[3] = 32;
    input.data = (void*)data;
    input.data_size = bytes;
    return input;
}

typedef struct {
    ef_session_manager_t* manager;
    const ef_runtime_resolution_t* resolution;
    const ef_session_open_options_t* options;
    ef_session_t* session;
    ef_status_t status;
} OpenThreadContext;

static void* open_thread(void* raw) {
    OpenThreadContext* ctx = (OpenThreadContext*)raw;
    ctx->session = NULL;
    ctx->status = ef_session_open(ctx->manager, ctx->resolution, ctx->options, &ctx->session);
    return NULL;
}

/* Executes one golden comparison through ef_session_execute and prints metric. */
static int run_golden_execute(ef_session_t* session, const ef_tensor_desc_t* input,
                              const float* expected, double* max_error_out) {
    ef_buf_t* output = NULL;
    const ef_status_t status = ef_session_execute(session, input, &output);
    if (status != EF_OK || output == NULL) return 0;
    const void* view = NULL;
    size_t size = 0;
    if (ef_buf_data(output, &view, &size) != EF_OK || size != 10 * sizeof(float)) {
        ef_buf_release(output);
        return 0;
    }
    double max_error = 0.0;
    const int ok = compare_output((const float*)view, expected, 10, &max_error);
    ef_buf_release(output);
    if (max_error_out != NULL && max_error > *max_error_out) *max_error_out = max_error;
    return ok;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <tinycnn.pte> <input.f32> <expected.f32>\n", argv[0]);
        return 2;
    }
    const char* model_path = argv[1];
    const char* input_path = argv[2];
    const char* expected_path = argv[3];
    const size_t input_bytes = (size_t)(1 * 3 * 32 * 32) * sizeof(float);
    const size_t output_bytes = (size_t)10 * sizeof(float);

    unsigned char* input_data = read_file(input_path, input_bytes);
    CHECK(input_data != NULL);
    unsigned char* expected_raw = read_file(expected_path, output_bytes);
    CHECK(expected_raw != NULL);
    const float* expected = (const float*)expected_raw;
    ef_tensor_desc_t input = make_input(input_data, input_bytes);

    char base[400];
    const char* parent = getenv("TMPDIR");
    if (parent == NULL || parent[0] == '\0') parent = "/tmp";
    snprintf(base, sizeof base, "%s/m4-session-XXXXXX", parent);
    CHECK(mkdtemp(base) != NULL);
    char registry_root[512];
    snprintf(registry_root, sizeof registry_root, "%s/registry", base);

    CHECK(ef_test_register_runtime_provider() == 0);

    ef_model_registry_config_t registry_config = {
        sizeof registry_config, EF_MODEL_REGISTRY_CONFIG_VERSION, registry_root, 0, 0};
    ef_model_registry_t* registry = NULL;
    CHECK(ef_model_registry_create(&registry_config, &registry) == EF_OK && registry != NULL);

    /* Signed imports for tinycnn v1 (M3 fixture) and v2 (M4 fixture). */
    const M3RuntimeCase* v1_case = find_v1_case();
    CHECK(v1_case != NULL);
    SignedHold v1_hold;
    signed_hold_init_v1(&v1_hold, v1_case);
    char v1_digest[65];
    CHECK(ef_model_manifest_digest(&v1_hold.manifest.manifest, v1_digest, sizeof v1_digest) ==
          EF_OK);
    CHECK(strcmp(v1_digest, v1_case->manifest_digest) == 0);

    SignedHold v2_hold;
    signed_hold_init_v2(&v2_hold);
    char v2_digest[65];
    CHECK(ef_model_manifest_digest(&v2_hold.manifest.manifest, v2_digest, sizeof v2_digest) ==
          EF_OK);
    CHECK(strcmp(v2_digest, M4_V2_MANIFEST_DIGEST) == 0);

    char trust_v1_root[512];
    snprintf(trust_v1_root, sizeof trust_v1_root, "%s/trust-v1", base);
    ef_trust_store_t* store_v1 = make_store(trust_v1_root, v1_case->publisher_id,
                                            M3_PUBLIC_KEY_A);
    CHECK(store_v1 != NULL);
    char trust_v2_root[512];
    snprintf(trust_v2_root, sizeof trust_v2_root, "%s/trust-v2", base);
    ef_trust_store_t* store_v2 = make_store(trust_v2_root, M4_V2_PUBLISHER_ID,
                                            M4_PUBLIC_KEY_A);
    CHECK(store_v2 != NULL);

    ef_trust_verdict_report_t v1_verdict;
    ef_trust_verdict_report_t v2_verdict;
    memset(&v1_verdict, 0, sizeof v1_verdict);
    memset(&v2_verdict, 0, sizeof v2_verdict);
    v1_verdict.struct_size = sizeof v1_verdict;
    v1_verdict.struct_version = EF_TRUST_VERDICT_VERSION;
    v2_verdict.struct_size = sizeof v2_verdict;
    v2_verdict.struct_version = EF_TRUST_VERDICT_VERSION;
    ef_model_record_t v1_record;
    ef_model_record_t v2_record;
    memset(&v1_record, 0, sizeof v1_record);
    memset(&v2_record, 0, sizeof v2_record);
    v1_record.struct_size = sizeof v1_record;
    v1_record.struct_version = EF_MODEL_RECORD_VERSION;
    v2_record.struct_size = sizeof v2_record;
    v2_record.struct_version = EF_MODEL_RECORD_VERSION;
    CHECK(ef_model_import_signed(registry, store_v1, &v1_hold.signed_manifest, NULL,
                                 model_path, 0, 1700000000, &v1_verdict, &v1_record) == EF_OK);
    CHECK(v1_verdict.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(v1_record.state == EF_MODEL_STATE_INSTALLED);
    CHECK(ef_model_import_signed(registry, store_v2, &v2_hold.signed_manifest, NULL,
                                 model_path, 0, 1700000000, &v2_verdict, &v2_record) == EF_OK);
    CHECK(v2_verdict.verdict == EF_TRUST_VERDICT_TRUSTED);
    CHECK(v2_record.state == EF_MODEL_STATE_INSTALLED);

    ef_runtime_capabilities_t caps;
    memset(&caps, 0, sizeof caps);
    caps.struct_size = sizeof caps;
    caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    CHECK(ef_runtime_probe_capabilities(&caps) == EF_OK);
    CHECK(strcmp(caps.runtime_id, "executorch") == 0);

    ef_runtime_resolution_t resolution_v1;
    ef_runtime_resolution_t resolution_v2;
    memset(&resolution_v1, 0, sizeof resolution_v1);
    memset(&resolution_v2, 0, sizeof resolution_v2);
    resolution_v1.struct_size = sizeof resolution_v1;
    resolution_v1.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    resolution_v2.struct_size = sizeof resolution_v2;
    resolution_v2.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &caps, &v1_verdict,
                                   &resolution_v1) == EF_OK);
    CHECK(resolution_v1.verdict == EF_MODEL_VERDICT_COMPATIBLE);
    CHECK(ef_runtime_resolve_model(registry, "tinycnn", 2, "fp32", NULL, &caps, &v2_verdict,
                                   &resolution_v2) == EF_OK);
    CHECK(resolution_v2.verdict == EF_MODEL_VERDICT_COMPATIBLE);

    double overall_max_error = 0.0;
    ef_session_open_options_t options_default;
    options_init(&options_default, "sync-default");
    ef_session_open_options_t options_alt;
    options_init(&options_alt, "sync-alt");

    /* 1. Manager config validation + concurrent same-key open/pool + parity. */
    {
        ef_session_manager_t* bad_manager = NULL;
        CHECK(ef_session_manager_create(NULL, &bad_manager) == EF_INVALID_ARGUMENT);
        ef_session_manager_config_t bad;
        manager_config_init(&bad, registry, 1, 1, 1, 1, 1000, 1000, 1000, 0, 1000);
        CHECK(ef_session_manager_create(&bad, &bad_manager) == EF_INVALID_ARGUMENT);
        CHECK(bad_manager == NULL);
        manager_config_init(&bad, NULL, 1, 1, 1, 1, 10000, 1000, 1000, 0, 1000);
        CHECK(ef_session_manager_create(&bad, &bad_manager) == EF_INVALID_HANDLE);
        CHECK(bad_manager == NULL);

        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 4, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK && manager != NULL);

        OpenThreadContext first;
        OpenThreadContext second;
        first.manager = manager;
        first.resolution = &resolution_v1;
        first.options = &options_default;
        second.manager = manager;
        second.resolution = &resolution_v1;
        second.options = &options_default;
        pthread_t threads[2];
        CHECK(pthread_create(&threads[0], NULL, open_thread, &first) == 0);
        CHECK(pthread_create(&threads[1], NULL, open_thread, &second) == 0);
        pthread_join(threads[0], NULL);
        pthread_join(threads[1], NULL);
        CHECK(first.status == EF_OK && first.session != NULL);
        CHECK(second.status == EF_OK && second.session != NULL);
        ef_session_info_t info1 = get_info(first.session);
        ef_session_info_t info2 = get_info(second.session);
        CHECK(strcmp(info1.key.key_digest, info2.key.key_digest) == 0);
        CHECK(info1.load_attempt == info2.load_attempt);
        CHECK(info1.state == EF_SESSION_STATE_READY);
        ef_session_manager_stats_t stats = get_stats(manager);
        CHECK(stats.load_attempts == 1);
        CHECK(stats.sessions_total == 1);
        CHECK(stats.sessions_ready == 1);
        CHECK(stats.pool_hits + stats.single_flight_joins == 1);
        CHECK(stats.model_reserved_bytes == 30000);
        CHECK(stats.runtime_overhead_reserved_bytes == 5000);
        CHECK(stats.budget_bytes == 90000);

        ef_tensor_desc_t spec;
        memset(&spec, 0, sizeof spec);
        spec.struct_size = sizeof spec;
        spec.struct_version = EF_TENSOR_DESC_VERSION;
        CHECK(ef_session_input_spec(first.session, &spec) == EF_OK);
        CHECK(spec.dtype == EF_DTYPE_FLOAT32 && spec.rank == 4 && spec.shape[0] == 1 &&
              spec.shape[1] == 3 && spec.shape[2] == 32 && spec.shape[3] == 32 &&
              spec.data_size == input_bytes && spec.data == NULL);
        memset(&spec, 0, sizeof spec);
        spec.struct_size = sizeof spec;
        spec.struct_version = EF_TENSOR_DESC_VERSION;
        CHECK(ef_session_output_spec(first.session, &spec) == EF_OK);
        CHECK(spec.dtype == EF_DTYPE_FLOAT32 && spec.rank == 2 && spec.shape[0] == 1 &&
              spec.shape[1] == 10 && spec.data_size == output_bytes && spec.data == NULL);
        ef_buf_t* out = NULL;
        CHECK(ef_session_execute(first.session, &input, &out) == EF_OK && out != NULL);
        const void* view = NULL;
        size_t view_size = 0;
        CHECK(ef_buf_data(out, &view, &view_size) == EF_OK && view_size == output_bytes);
        double max_error = 0.0;
        CHECK(compare_output((const float*)view, expected, 10, &max_error));
        if (max_error > overall_max_error) overall_max_error = max_error;
        ef_buf_release(out);

        // Reuse same key returns the same session identity (pool hit).
        ef_session_t* third = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &third) == EF_OK);
        CHECK(third != NULL);
        ef_session_info_t info3 = get_info(third);
        CHECK(strcmp(info3.key.key_digest, info1.key.key_digest) == 0);
        CHECK(info3.load_attempt == info1.load_attempt);
        stats = get_stats(manager);
        CHECK(stats.load_attempts == 1);
        CHECK(stats.pool_hits == 1);
        CHECK(stats.sessions_total == 1);

        CHECK(ef_session_release(second.session) == EF_OK);
        CHECK(ef_session_release(second.session) == EF_INVALID_HANDLE);
        CHECK(ef_session_release(third) == EF_OK);
        CHECK(ef_session_close(first.session) == EF_OK);
        CHECK(get_info(first.session).state == EF_SESSION_STATE_CLOSED);
        stats = get_stats(manager);
        CHECK(stats.sessions_total == 0);
        CHECK(stats.accounted_bytes == 0);
        CHECK(ef_session_release(first.session) == EF_OK);
        CHECK(ef_session_release(first.session) == EF_INVALID_HANDLE);
        CHECK(ef_session_get_info(first.session, &(ef_session_info_t){sizeof(ef_session_info_t),
                                  EF_SESSION_INFO_VERSION}) == EF_INVALID_HANDLE);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_open_single_flight_pool_parity");

    /* 2. Lease lifecycle, lease execution, close/drain, output ownership. */
    {
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 2, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_t* session = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &session) == EF_OK);
        ef_session_lease_t* lease1 = NULL;
        ef_session_lease_t* lease2 = NULL;
        ef_session_lease_t* lease3 = NULL;
        CHECK(ef_session_lease_acquire(session, &lease1) == EF_OK && lease1 != NULL);
        CHECK(ef_session_lease_acquire(session, &lease2) == EF_OK && lease2 != NULL);
        CHECK(ef_session_lease_acquire(session, &lease3) == EF_BUSY && lease3 == NULL);
        ef_session_info_t info = get_info(session);
        CHECK(info.active_leases == 2);
        CHECK(info.reserved_working_set_bytes == 4000);
        ef_session_manager_stats_t stats = get_stats(manager);
        CHECK(stats.active_leases == 2);
        CHECK(stats.working_set_reserved_bytes == 4000);

        ef_buf_t* first = NULL;
        CHECK(ef_session_lease_execute(lease1, &input, &first) == EF_OK && first != NULL);
        const void* first_view = NULL;
        size_t first_size = 0;
        CHECK(ef_buf_data(first, &first_view, &first_size) == EF_OK &&
              first_size == output_bytes);
        double max_error = 0.0;
        CHECK(compare_output((const float*)first_view, expected, 10, &max_error));
        if (max_error > overall_max_error) overall_max_error = max_error;

        CHECK(ef_session_close(session) == EF_OK);
        info = get_info(session);
        CHECK(info.state == EF_SESSION_STATE_DRAINING);
        ef_session_lease_t* blocked = NULL;
        CHECK(ef_session_lease_acquire(session, &blocked) == EF_BUSY);
        CHECK(blocked == NULL);
        ef_buf_t* second = NULL;
        CHECK(ef_session_lease_execute(lease2, &input, &second) == EF_OK && second != NULL);
        CHECK(second != first);
        CHECK(ef_session_lease_release(lease2) == EF_OK);
        CHECK(get_info(session).state == EF_SESSION_STATE_DRAINING);
        stats = get_stats(manager);
        CHECK(stats.working_set_reserved_bytes == 2000);
        CHECK(stats.sessions_draining == 1);
        CHECK(ef_session_lease_release(lease1) == EF_OK);
        CHECK(ef_session_lease_release(lease1) == EF_INVALID_HANDLE);
        CHECK(ef_session_lease_release(NULL) == EF_INVALID_HANDLE);
        info = get_info(session);
        CHECK(info.state == EF_SESSION_STATE_CLOSED);
        CHECK(info.active_leases == 0);
        stats = get_stats(manager);
        CHECK(stats.sessions_total == 0);
        CHECK(stats.active_leases == 0);
        CHECK(stats.working_set_reserved_bytes == 0);
        CHECK(stats.accounted_bytes == 0);
        const void* retained_view = NULL;
        size_t retained_size = 0;
        CHECK(ef_buf_data(first, &retained_view, &retained_size) == EF_OK &&
              retained_size == output_bytes &&
              memcmp(first_view, retained_view, output_bytes) == 0);
        ef_buf_release(first);
        ef_buf_release(second);
        CHECK(ef_session_close(session) == EF_OK);
        CHECK(ef_session_release(session) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_lease_close_drain_ownership");

    /* 3. Manager shutdown with an active lease drains only after release. */
    {
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 2, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_t* session = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &session) == EF_OK);
        ef_session_lease_t* lease = NULL;
        CHECK(ef_session_lease_acquire(session, &lease) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_BUSY);
        ef_session_t* rejected = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &rejected) ==
              EF_INVALID_STATE);
        CHECK(rejected == NULL);
        CHECK(ef_session_lease_release(lease) == EF_OK);
        CHECK(get_info(session).state == EF_SESSION_STATE_CLOSED);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        CHECK(ef_session_release(session) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_shutdown_active_lease_drain");

    /* 4. Explicit quarantine blocks leases/open, tracks reason, recovers after close. */
    {
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 2, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_t* session = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &session) == EF_OK);
        ef_session_info_t before = get_info(session);
        CHECK(ef_session_quarantine(session, "operator reported unsafe runtime state") == EF_OK);
        ef_session_info_t info = get_info(session);
        CHECK(info.state == EF_SESSION_STATE_QUARANTINED);
        CHECK(strstr(info.quarantine_reason, "unsafe") != NULL);
        CHECK(info.reserved_model_bytes == 0);
        CHECK(info.reserved_working_set_bytes == 0);
        ef_session_manager_stats_t stats = get_stats(manager);
        CHECK(stats.sessions_quarantined == 1);
        CHECK(stats.accounted_bytes == 0);
        ef_session_lease_t* lease = NULL;
        CHECK(ef_session_lease_acquire(session, &lease) == EF_INVALID_STATE);
        ef_buf_t* out = NULL;
        CHECK(ef_session_execute(session, &input, &out) == EF_INVALID_STATE && out == NULL);
        ef_session_t* blocked = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &blocked) ==
              EF_INVALID_STATE);
        CHECK(blocked == NULL);
        CHECK(ef_session_quarantine(session, "reason with bad\001control") ==
              EF_INVALID_ARGUMENT);
        CHECK(ef_session_close(session) == EF_OK);
        CHECK(get_info(session).state == EF_SESSION_STATE_CLOSED);
        CHECK(ef_session_release(session) == EF_OK);
        ef_session_t* fresh = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &fresh) == EF_OK);
        ef_session_info_t recovered = get_info(fresh);
        CHECK(recovered.state == EF_SESSION_STATE_READY);
        CHECK(recovered.load_attempt > before.load_attempt);
        CHECK(run_golden_execute(fresh, &input, expected, &overall_max_error));
        CHECK(ef_session_close(fresh) == EF_OK);
        CHECK(ef_session_release(fresh) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_quarantine_recovery");

    /* 5. Pool limits, distinct keys (version/config/options), no silent reuse. */
    {
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 1, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_t* v1_session = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &v1_session) == EF_OK);
        ef_session_t* v2_session = NULL;
        CHECK(ef_session_open(manager, &resolution_v2, &options_default, &v2_session) == EF_QUOTA);
        CHECK(v2_session == NULL);
        ef_session_t* alt_session = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_alt, &alt_session) == EF_QUOTA);
        CHECK(alt_session == NULL);
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &v2_session) == EF_OK);
        CHECK(v2_session != NULL);
        ef_session_info_t i1 = get_info(v1_session);
        ef_session_info_t i2 = get_info(v2_session);
        CHECK(strcmp(i1.key.key_digest, i2.key.key_digest) == 0);
        CHECK(ef_session_release(v2_session) == EF_OK);
        CHECK(ef_session_close(v1_session) == EF_OK);
        CHECK(ef_session_release(v1_session) == EF_OK);
        CHECK(ef_session_open(manager, &resolution_v2, &options_default, &v2_session) == EF_OK);
        i2 = get_info(v2_session);
        CHECK(i2.key.version == 2);
        CHECK(strcmp(i2.key.manifest_digest, M4_V2_MANIFEST_DIGEST) == 0);
        CHECK(strcmp(i1.key.key_digest, i2.key.key_digest) != 0);
        CHECK(ef_session_close(v2_session) == EF_OK);
        CHECK(ef_session_release(v2_session) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_pool_limits_distinct_keys");

    /* 6. Accounted memory budget, EF_QUOTA, pressure eviction, pinned protection. */
    {
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 2, 2, 2, 3, 20000, 2000, 6000, 1000, 3000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_t* s1 = NULL;
        ef_session_t* s2 = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &s1) == EF_OK);
        CHECK(ef_session_open(manager, &resolution_v2, &options_default, &s2) == EF_OK);
        ef_session_manager_stats_t stats = get_stats(manager);
        CHECK(stats.budget_bytes == 18000);
        CHECK(stats.sessions_ready == 2);
        CHECK(stats.committed_bytes == 14000);
        CHECK(stats.model_reserved_bytes == 12000);
        CHECK(stats.runtime_overhead_reserved_bytes == 2000);
        ef_session_lease_t* lease1 = NULL;
        ef_session_lease_t* lease2 = NULL;
        CHECK(ef_session_lease_acquire(s1, &lease1) == EF_OK);
        stats = get_stats(manager);
        CHECK(stats.working_set_reserved_bytes == 3000);
        CHECK(stats.accounted_bytes == 17000);
        CHECK(ef_session_lease_acquire(s2, &lease2) == EF_QUOTA);
        CHECK(lease2 == NULL);
        CHECK(get_stats(manager).active_leases == 1);
        CHECK(ef_session_lease_release(lease1) == EF_OK);
        CHECK(ef_session_lease_acquire(s2, &lease2) == EF_OK);
        CHECK(ef_session_manager_apply_memory_pressure(manager, 40) == EF_OK);
        stats = get_stats(manager);
        CHECK(stats.budget_bytes == 10800);
        CHECK(stats.pressure_events == 1);
        CHECK(stats.sessions_ready == 1);
        CHECK(stats.sessions_closed == 1);
        CHECK(stats.active_leases == 1);
        CHECK(stats.working_set_reserved_bytes == 3000);
        CHECK(stats.model_reserved_bytes == 6000);
        CHECK(stats.accounted_bytes == 10000);
        CHECK(get_info(s1).state == EF_SESSION_STATE_CLOSED);
        CHECK(get_info(s2).state == EF_SESSION_STATE_READY);
        ef_session_lease_t* lease3 = NULL;
        CHECK(ef_session_lease_acquire(s2, &lease3) == EF_QUOTA);
        CHECK(lease3 == NULL);
        ef_session_t* s3 = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &s3) == EF_QUOTA);
        CHECK(s3 == NULL);
        CHECK(ef_session_manager_apply_memory_pressure(manager, 0) == EF_INVALID_ARGUMENT);
        CHECK(ef_session_manager_apply_memory_pressure(manager, 101) == EF_INVALID_ARGUMENT);
        CHECK(ef_session_lease_release(lease2) == EF_OK);
        stats = get_stats(manager);
        CHECK(stats.accounted_bytes == 7000);
        CHECK(ef_session_close(s2) == EF_OK);
        CHECK(get_stats(manager).accounted_bytes == 0);
        CHECK(ef_session_release(s1) == EF_OK);
        CHECK(ef_session_release(s2) == EF_OK);
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &s3) == EF_OK);
        CHECK(ef_session_close(s3) == EF_OK);
        CHECK(ef_session_release(s3) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_memory_budget_pressure_pinning");

    /* 7. M1 activation change does not retarget pinned v1; v2 is distinct. */
    {
        uint64_t generation = 0;
        CHECK(ef_model_activate(registry, "tinycnn", 1, "fp32", 0, &generation) == EF_OK);
        const uint64_t generation_v1 = generation;
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 3, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_t* pinned_v1 = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &pinned_v1) == EF_OK);
        CHECK(ef_model_activate(registry, "tinycnn", 2, "fp32", generation_v1, &generation) ==
              EF_OK);
        CHECK(generation > generation_v1);
        ef_session_t* pinned_v2 = NULL;
        CHECK(ef_session_open(manager, &resolution_v2, &options_default, &pinned_v2) == EF_OK);
        ef_session_info_t i1 = get_info(pinned_v1);
        ef_session_info_t i2 = get_info(pinned_v2);
        CHECK(i1.key.version == 1);
        CHECK(i2.key.version == 2);
        CHECK(strcmp(i1.key.manifest_digest, v1_digest) == 0);
        CHECK(strcmp(i2.key.manifest_digest, v2_digest) == 0);
        CHECK(strcmp(i1.key.key_digest, i2.key.key_digest) != 0);
        CHECK(get_stats(manager).sessions_ready == 2);
        CHECK(run_golden_execute(pinned_v1, &input, expected, &overall_max_error));
        CHECK(run_golden_execute(pinned_v2, &input, expected, &overall_max_error));
        CHECK(ef_session_close(pinned_v1) == EF_OK);
        CHECK(get_info(pinned_v1).state == EF_SESSION_STATE_CLOSED);
        CHECK(get_info(pinned_v2).state == EF_SESSION_STATE_READY);
        CHECK(run_golden_execute(pinned_v2, &input, expected, &overall_max_error));
        CHECK(ef_session_close(pinned_v2) == EF_OK);
        CHECK(ef_session_release(pinned_v1) == EF_OK);
        CHECK(ef_session_release(pinned_v2) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        ef_session_manager_destroy(manager);
    }
    PASS_CASE("session_activation_pin_preserved");

    /* 8. Stale/argument errors and runtime-provider unavailable are explicit. */
    {
        ef_session_manager_config_t config;
        manager_config_init(&config, registry, 2, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager = NULL;
        CHECK(ef_session_manager_create(&config, &manager) == EF_OK);
        ef_session_open_options_t bad_options = options_default;
        bad_options.device_platform = "bad platform";
        ef_session_t* rejected = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &bad_options, &rejected) ==
              EF_INVALID_ARGUMENT);
        CHECK(rejected == NULL);
        ef_runtime_resolution_t stale = resolution_v1;
        snprintf(stale.manifest_digest, sizeof stale.manifest_digest, "%s",
                 "0000000000000000000000000000000000000000000000000000000000000000");
        CHECK(ef_session_open(manager, &stale, &options_default, &rejected) == EF_STALE);
        CHECK(rejected == NULL);
        CHECK(get_stats(manager).accounted_bytes == 0);
        ef_session_t* session = NULL;
        CHECK(ef_session_open(manager, &resolution_v1, &options_default, &session) == EF_OK);
        ef_tensor_desc_t bad_input = input;
        bad_input.shape[2] = 16;
        ef_buf_t* out = NULL;
        CHECK(ef_session_execute(session, &bad_input, &out) == EF_INVALID_ARGUMENT &&
              out == NULL);
        ef_session_lease_t* lease = NULL;
        CHECK(ef_session_lease_acquire(session, &lease) == EF_OK);
        CHECK(ef_session_lease_execute(lease, &bad_input, &out) == EF_INVALID_ARGUMENT &&
              out == NULL);
        CHECK(ef_session_lease_release(lease) == EF_OK);
        CHECK(ef_session_lease_release(lease) == EF_INVALID_HANDLE);
        ef_session_manager_stats_t stats;
        memset(&stats, 0, sizeof stats);
        stats.struct_size = sizeof stats;
        stats.struct_version = 99;
        CHECK(ef_session_manager_get_stats(manager, &stats) == EF_INVALID_ARGUMENT);
        CHECK(ef_session_get_info(NULL, &(ef_session_info_t){sizeof(ef_session_info_t),
                                   EF_SESSION_INFO_VERSION}) == EF_INVALID_HANDLE);

        CHECK(ef_test_clear_runtime_provider() == 0);
        ef_runtime_capabilities_t empty;
        memset(&empty, 0, sizeof empty);
        empty.struct_size = sizeof empty;
        empty.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        CHECK(ef_runtime_probe_capabilities(&empty) == EF_NOT_SUPPORTED);
        ef_session_manager_config_t config2;
        manager_config_init(&config2, registry, 2, 2, 2, 3, 100000, 10000, 30000, 5000, 2000);
        ef_session_manager_t* manager2 = NULL;
        CHECK(ef_session_manager_create(&config2, &manager2) == EF_OK);
        ef_session_t* blocked = NULL;
        CHECK(ef_session_open(manager2, &resolution_v1, &options_default, &blocked) ==
              EF_NOT_SUPPORTED);
        CHECK(blocked == NULL);
        CHECK(get_stats(manager2).accounted_bytes == 0);
        CHECK(ef_session_close(session) == EF_OK);
        CHECK(ef_session_release(session) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager) == EF_OK);
        CHECK(ef_session_manager_shutdown(manager2) == EF_OK);
        ef_session_manager_destroy(manager);
        ef_session_manager_destroy(manager2);
    }
    PASS_CASE("session_errors_runtime_unavailable_explicit");

    printf("M4_METRIC parity_max_abs_error %.9g\n", overall_max_error);

    ef_trust_store_destroy(store_v1);
    ef_trust_store_destroy(store_v2);
    ef_model_registry_destroy(registry);
    free(input_data);
    free(expected_raw);
    printf("M4 ABI OK: session lifecycle, leases, pooling, accounting, quarantine, pinning passed\n");
    return 0;
}
