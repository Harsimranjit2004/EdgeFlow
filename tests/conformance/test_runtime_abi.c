/* M3 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Exercises runtime capability provenance/freshness/serialization, pinned
 * model/runtime resolution over the M1 registry with M2 trust verdicts, and
 * execution of the pinned TinyCNN artifact through the real ExecuTorch adapter
 * via the M0 predictor ABI (EdgeFlow-owned output buffers). Prints
 * machine-readable M3_CASE lines consumed by scripts/run_m3_runtime_gate.py.
 */
#include <edgeflow/edgeflow.h>
#include "fixtures/m3_runtime_fixtures.h"

#include <math.h>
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

#define PASS_CASE(name) printf("M3_CASE %s PASS\n", name)

#define M3_ATOL 1e-5
#define M3_RTOL 1e-4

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
        const double allowed = M3_ATOL + M3_RTOL * fabs(reference);
        if (diff > worst) worst = diff;
        if (diff > allowed) all_ok = 0;
    }
    *max_error = worst;
    return all_ok;
}

/* ---- manifest + signed holds for the tinycnn fixtures ---- */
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
    const char* ops[4];
    uint32_t op_count;
    uint64_t capabilities;
    char artifact_path[EF_MODEL_ARTIFACT_PATH_MAX + 1];
    char artifact_sha[EF_MODEL_DIGEST_HEX + 1];
    uint64_t artifact_size;
    int64_t version;
    ef_model_artifact_t artifact;
    ef_model_manifest_t manifest;
} ManifestHold;

static void manifest_hold_init(ManifestHold* h, const M3RuntimeCase* fixture) {
    memset(h, 0, sizeof *h);
    snprintf(h->model_id, sizeof h->model_id, "%s", fixture->model_id);
    snprintf(h->variant, sizeof h->variant, "%s", "fp32");
    snprintf(h->precision, sizeof h->precision, "%s", "fp32");
    snprintf(h->backend, sizeof h->backend, "%s", "cpu");
    snprintf(h->quality, sizeof h->quality, "%s", "full");
    snprintf(h->license, sizeof h->license, "%s", "Apache-2.0");
    snprintf(h->format, sizeof h->format, "%s", "pte");
    snprintf(h->runtime_id, sizeof h->runtime_id, "%s", "");
    snprintf(h->required_precision, sizeof h->required_precision, "%s", "fp32");
    snprintf(h->required_backend, sizeof h->required_backend, "%s", "cpu");
    if (strcmp(fixture->name, "TINYCNN_OP") == 0) {
        h->ops[0] = "aten::conv2d";
        h->op_count = 1;
    } else {
        h->op_count = 0;
    }
    h->capabilities = EF_MODEL_CAP_CPU;
    snprintf(h->artifact_path, sizeof h->artifact_path, "%s", M3_TINYCNN_PATH);
    snprintf(h->artifact_sha, sizeof h->artifact_sha, "%s", M3_TINYCNN_SHA);
    h->artifact_size = M3_TINYCNN_SIZE;
    h->version = 1;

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
    m->version = 1;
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
    m->input.dimensions[0] = (uint32_t)fixture->input_dims[0];
    m->input.dimensions[1] = (uint32_t)fixture->input_dims[1];
    m->input.dimensions[2] = (uint32_t)fixture->input_dims[2];
    m->input.dimensions[3] = (uint32_t)fixture->input_dims[3];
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
    for (uint32_t i = 0; i < h->op_count; ++i) m->constraints.required_ops[i] = h->ops[i];
    m->constraints.required_op_count = h->op_count;
    m->constraints.required_capabilities = h->capabilities;
}

typedef struct {
    const M3RuntimeCase* fixture;
    ManifestHold manifest;
    ef_trust_signature_t signature;
    ef_signed_manifest_t signed_manifest;
} SignedHold;

static const M3RuntimeCase* find_case(const char* name) {
    for (unsigned i = 0; i < M3_RUNTIME_CASE_COUNT; ++i) {
        if (strcmp(M3_RUNTIME_CASES[i].name, name) == 0) return &M3_RUNTIME_CASES[i];
    }
    return NULL;
}

static void signed_hold_init(SignedHold* hold, const char* case_name) {
    memset(hold, 0, sizeof *hold);
    const M3RuntimeCase* fixture = find_case(case_name);
    hold->fixture = fixture;
    manifest_hold_init(&hold->manifest, fixture);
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

static void key_init(ef_trust_key_t* key, const char* publisher) {
    memset(key, 0, sizeof *key);
    key->struct_size = sizeof *key;
    key->struct_version = EF_TRUST_KEY_VERSION;
    snprintf(key->publisher_id, sizeof key->publisher_id, "%s", publisher);
    snprintf(key->key_id, sizeof key->key_id, "%s", "key-a");
    key->algorithm = "ed25519";
    memcpy(key->public_key, M3_PUBLIC_KEY_A, 32);
    key->key_state = EF_TRUST_KEY_ACTIVE;
}

static ef_trust_store_t* make_store(const char* root, const char* publisher) {
    ef_trust_key_t key;
    key_init(&key, publisher);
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

static void resolution_init(ef_runtime_resolution_t* r) {
    memset(r, 0, sizeof *r);
    r->struct_size = sizeof *r;
    r->struct_version = EF_RUNTIME_RESOLUTION_VERSION;
}

static void caps_init(ef_runtime_capabilities_t* c) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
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

static int is_hex64(const char* s) {
    if (s == NULL || strlen(s) != 64) return 0;
    for (int i = 0; i < 64; ++i) {
        const char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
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

    char base[400];
    const char* parent = getenv("TMPDIR");
    if (parent == NULL || parent[0] == '\0') parent = "/tmp";
    snprintf(base, sizeof base, "%s/m3-runtime-XXXXXX", parent);
    CHECK(mkdtemp(base) != NULL);
    char registry_root[512];
    snprintf(registry_root, sizeof registry_root, "%s/registry", base);
    char engine_root[512];
    snprintf(engine_root, sizeof engine_root, "%s/engine", base);

    CHECK(ef_test_register_runtime_provider() == 0);

    ef_model_registry_config_t registry_config = {
        sizeof registry_config, EF_MODEL_REGISTRY_CONFIG_VERSION, registry_root, 0, 0};
    ef_model_registry_t* registry = NULL;
    CHECK(ef_model_registry_create(&registry_config, &registry) == EF_OK && registry != NULL);

    ef_engine_config_t engine_config = {
        sizeof engine_config, EF_ENGINE_CONFIG_VERSION, 2, engine_root, 0};
    ef_engine_t* engine = NULL;
    CHECK(ef_engine_create(&engine_config, &engine) == EF_OK && engine != NULL);

    /* 1. Capability probe: provenance, tri-state, configured vs observed backend. */
    ef_runtime_capabilities_t caps;
    caps_init(&caps);
    CHECK(ef_runtime_probe_capabilities(&caps) == EF_OK);
    CHECK(strcmp(caps.runtime_id, "executorch") == 0);
    CHECK(caps.runtime_version[0] != '\0' && caps.build_id[0] != '\0');
    CHECK(caps.report_version[0] != '\0');
    CHECK(caps.runtime_abi_version >= 1);
    CHECK(caps.source[0] != '\0' && caps.confidence <= 100);
    CHECK(caps.supported_format_count >= 1 &&
          strcmp(caps.supported_formats[0], "pte") == 0);
    CHECK(caps.supported_precision_count >= 1 &&
          strcmp(caps.supported_precisions[0], "fp32") == 0);
    CHECK(caps.operator_inventory_known == 0 && caps.supported_op_count == 0);
    for (uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) {
        CHECK(caps.capability_state[i] <= EF_CAPABILITY_SUPPORTED);
    }
    CHECK(caps.capability_state[0] == EF_CAPABILITY_SUPPORTED);
    CHECK(strcmp(caps.configured_backend, "cpu") == 0);
    CHECK(strcmp(caps.observed_backend, "unknown") == 0);
    CHECK(is_hex64(caps.snapshot_key));
    PASS_CASE("probe_capabilities_provenance");

    /* 2. Deterministic serialization and snapshot staleness/invalidation. */
    {
        char text1[2048];
        char text2[2048];
        size_t size1 = 0;
        size_t size2 = 0;
        CHECK(ef_runtime_capabilities_serialize(&caps, text1, sizeof text1, &size1) == EF_OK);
        CHECK(ef_runtime_capabilities_serialize(&caps, text2, sizeof text2, &size2) == EF_OK);
        CHECK(size1 == size2 && strcmp(text1, text2) == 0);
        CHECK(strstr(text1, "runtime_id=executorch\n") != NULL);
        CHECK(strstr(text1, "operator_inventory_known=0\n") != NULL);
        CHECK(strstr(text1, "configured_backend=cpu\n") != NULL);
        CHECK(strstr(text1, "observed_backend=unknown\n") != NULL);
        CHECK(strstr(text1, "snapshot_key=") != NULL);
        char small[8];
        size_t needed = 0;
        CHECK(ef_runtime_capabilities_serialize(&caps, small, sizeof small, &needed) ==
              EF_INVALID_ARGUMENT);
        CHECK(needed == size1);

        uint32_t stale = 99;
        CHECK(ef_runtime_capabilities_is_stale(&caps, &caps, &stale) == EF_OK && stale == 0);
        ef_runtime_capabilities_t newer = caps;
        snprintf(newer.runtime_version, sizeof newer.runtime_version, "%s", "1.5.1");
        snprintf(newer.build_id, sizeof newer.build_id, "%s", "1.5.1+different");
        snprintf(newer.report_version, sizeof newer.report_version, "%s", "1.5.1+different");
        CHECK(ef_runtime_capabilities_finalize(&newer) == EF_OK);
        CHECK(strcmp(newer.snapshot_key, caps.snapshot_key) != 0);
        CHECK(ef_runtime_capabilities_is_stale(&caps, &newer, &stale) == EF_OK && stale == 1);
        CHECK(ef_runtime_capabilities_is_stale(&newer, &newer, &stale) == EF_OK && stale == 0);
        ef_runtime_capabilities_t observed = caps;
        snprintf(observed.observed_backend, sizeof observed.observed_backend, "%s", "cpu");
        CHECK(ef_runtime_capabilities_finalize(&observed) == EF_OK);
        CHECK(strcmp(observed.snapshot_key, caps.snapshot_key) != 0);
        char text3[2048];
        size_t size3 = 0;
        CHECK(ef_runtime_capabilities_serialize(&observed, text3, sizeof text3, &size3) == EF_OK);
        CHECK(strstr(text3, "observed_backend=cpu\n") != NULL);
        CHECK(strcmp(text1, text3) != 0);

        ef_runtime_capabilities_t bad = caps;
        snprintf(bad.runtime_version, sizeof bad.runtime_version, "%s", "1.5.1");
        /* fact changed without refinalize: malformed payload rejected */
        CHECK(ef_runtime_capabilities_serialize(&bad, text1, sizeof text1, &size1) ==
              EF_INVALID_ARGUMENT);
        bad = caps;
        bad.flags = 1;
        CHECK(ef_runtime_capabilities_finalize(&bad) == EF_INVALID_ARGUMENT);
        bad = caps;
        bad.confidence = 101;
        CHECK(ef_runtime_capabilities_finalize(&bad) == EF_INVALID_ARGUMENT);
        CHECK(ef_runtime_capabilities_is_stale(&caps, NULL, &stale) == EF_INVALID_ARGUMENT);
        PASS_CASE("capability_serialization_staleness");
    }

    /* 3. Signed imports for the tinycnn fixture models. */
    ef_trust_store_t* stores[3] = {NULL, NULL, NULL};
    const char* case_names[3] = {"TINYCNN_VALID", "TINYCNN_OP", "TINYCNN_BAD_CONTRACT"};
    ef_trust_verdict_report_t reports[3];
    SignedHold holds[3];
    for (int i = 0; i < 3; ++i) {
        SignedHold* hold = &holds[i];
        signed_hold_init(hold, case_names[i]);
        CHECK(hold->fixture != NULL);
        char digest[65];
        CHECK(ef_model_manifest_digest(&hold->manifest.manifest, digest, sizeof digest) == EF_OK);
        CHECK(strcmp(digest, hold->fixture->manifest_digest) == 0);
        char trust_root[512];
        snprintf(trust_root, sizeof trust_root, "%s/trust-%s", base, case_names[i]);
        stores[i] = make_store(trust_root, hold->fixture->publisher_id);
        CHECK(stores[i] != NULL);
        memset(&reports[i], 0, sizeof reports[i]);
        reports[i].struct_size = sizeof reports[i];
        reports[i].struct_version = EF_TRUST_VERDICT_VERSION;
        ef_model_record_t record;
        memset(&record, 0, sizeof record);
        record.struct_size = sizeof record;
        record.struct_version = EF_MODEL_RECORD_VERSION;
        CHECK(ef_model_import_signed(registry, stores[i], &hold->signed_manifest, NULL,
                                     model_path, 0, 1700000000, &reports[i], &record) == EF_OK);
        CHECK(reports[i].verdict == EF_TRUST_VERDICT_TRUSTED);
        CHECK(strcmp(reports[i].manifest_digest, hold->fixture->manifest_digest) == 0);
        CHECK(record.state == EF_MODEL_STATE_INSTALLED);
    }
    PASS_CASE("signed_import_tinycnn_fixtures");

    /* 4. Valid exact resolution (provided snapshot and NULL -> live probe). */
    ef_runtime_resolution_t valid_resolution;
    resolution_init(&valid_resolution);
    CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32",
                                   holds[0].fixture->manifest_digest, &caps, &reports[0],
                                   &valid_resolution) == EF_OK);
    CHECK(valid_resolution.verdict == EF_MODEL_VERDICT_COMPATIBLE);
    CHECK(valid_resolution.reasons == 0);
    CHECK(strcmp(valid_resolution.model_id, "tinycnn") == 0);
    CHECK(valid_resolution.version == 1);
    CHECK(strcmp(valid_resolution.variant, "fp32") == 0);
    CHECK(strcmp(valid_resolution.manifest_digest, holds[0].fixture->manifest_digest) == 0);
    CHECK(strcmp(valid_resolution.artifact_sha256, M3_TINYCNN_SHA) == 0);
    CHECK(valid_resolution.artifact_bytes == M3_TINYCNN_SIZE);
    CHECK(strcmp(valid_resolution.runtime_id, "executorch") == 0);
    CHECK(strcmp(valid_resolution.runtime_version, caps.runtime_version) == 0);
    CHECK(strcmp(valid_resolution.build_id, caps.build_id) == 0);
    CHECK(strcmp(valid_resolution.snapshot_key, caps.snapshot_key) == 0);
    CHECK(valid_resolution.state == EF_MODEL_STATE_INSTALLED);
    CHECK(strcmp(valid_resolution.detail, "compatible") == 0);

    ef_runtime_resolution_t live_resolution;
    resolution_init(&live_resolution);
    CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, NULL, &reports[0],
                                   &live_resolution) == EF_OK);
    CHECK(live_resolution.verdict == EF_MODEL_VERDICT_COMPATIBLE);
    CHECK(strcmp(live_resolution.snapshot_key, caps.snapshot_key) == 0);
    PASS_CASE("resolve_exact_valid");

    /* 5. Predictor create + warm + specs + TinyCNN golden parity + ownership. */
    {
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &valid_resolution, &predictor) ==
              EF_OK && predictor != NULL);
        CHECK(ef_predictor_warm(predictor) == EF_OK);
        ef_tensor_desc_t spec;
        memset(&spec, 0, sizeof spec);
        spec.struct_size = sizeof spec;
        spec.struct_version = EF_TENSOR_DESC_VERSION;
        CHECK(ef_predictor_input_spec(predictor, &spec) == EF_OK);
        CHECK(spec.dtype == EF_DTYPE_FLOAT32 && spec.rank == 4 &&
              spec.shape[0] == 1 && spec.shape[1] == 3 &&
              spec.shape[2] == 32 && spec.shape[3] == 32 &&
              spec.data_size == input_bytes && spec.data == NULL);
        memset(&spec, 0, sizeof spec);
        spec.struct_size = sizeof spec;
        spec.struct_version = EF_TENSOR_DESC_VERSION;
        CHECK(ef_predictor_output_spec(predictor, &spec) == EF_OK);
        CHECK(spec.dtype == EF_DTYPE_FLOAT32 && spec.rank == 2 &&
              spec.shape[0] == 1 && spec.shape[1] == 10 &&
              spec.data_size == output_bytes && spec.data == NULL);

        ef_tensor_desc_t input = make_input(input_data, input_bytes);
        ef_buf_t* first = NULL;
        CHECK(ef_predictor_predict(predictor, &input, &first) == EF_OK && first != NULL);
        const void* first_view = NULL;
        size_t first_size = 0;
        CHECK(ef_buf_data(first, &first_view, &first_size) == EF_OK && first_view != NULL &&
              first_size == output_bytes);
        double max_error = 0.0;
        CHECK(compare_output((const float*)first_view, expected, 10, &max_error));
        printf("M3_METRIC parity_max_abs_error %.9g\n", max_error);

        ef_buf_t* second = NULL;
        CHECK(ef_predictor_predict(predictor, &input, &second) == EF_OK && second != NULL);
        CHECK(second != first);
        ef_predictor_destroy(predictor);
        predictor = NULL;
        const void* view_after = NULL;
        size_t size_after = 0;
        CHECK(ef_buf_data(first, &view_after, &size_after) == EF_OK &&
              size_after == output_bytes &&
              memcmp(first_view, view_after, output_bytes) == 0);
        ef_buf_release(first);
        ef_buf_release(second);

        /* Repeated lifecycle: create/load/run/destroy again from same pin. */
        ef_predictor_t* again = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &valid_resolution, &again) ==
              EF_OK && again != NULL);
        ef_buf_t* third = NULL;
        CHECK(ef_predictor_predict(again, &input, &third) == EF_OK && third != NULL);
        ef_buf_release(third);
        ef_predictor_destroy(again);
    }
    PASS_CASE("predictor_pinned_parity_and_ownership");

    /* 6. Unknown operator inventory is probe-needed, not supported. */
    {
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn-op", 1, "fp32", NULL, &caps,
                                       &reports[1], &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_PROBE_NEEDED);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_OPERATOR_UNKNOWN) != 0);
        CHECK(resolution.reasons != 0);
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &resolution, &predictor) ==
              EF_INVALID_STATE);
        CHECK(predictor == NULL);
        PASS_CASE("unknown_operator_probe_needed");
    }

    /* 7. Untrusted / mismatched trust / digest pin mismatch / not installed. */
    {
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        ef_trust_verdict_report_t untrusted = reports[0];
        untrusted.verdict = EF_TRUST_VERDICT_UNTRUSTED;
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &caps,
                                       &untrusted, &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_TRUST_UNVERIFIED) != 0);

        resolution_init(&resolution);
        ef_trust_verdict_report_t wrong_digest = reports[0];
        snprintf(wrong_digest.manifest_digest, sizeof wrong_digest.manifest_digest, "%s",
                 "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &caps,
                                       &wrong_digest, &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_TRUST_MISMATCH) != 0);

        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32",
                                       "0000000000000000000000000000000000000000000000000000000000000000",
                                       &caps, &reports[0], &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_DIGEST_CHANGED) != 0);

        /* Registered-only record (never installed) is explicit NOT_INSTALLED. */
        SignedHold pending;
        signed_hold_init(&pending, "TINYCNN_VALID");
        snprintf(pending.manifest.model_id, sizeof pending.manifest.model_id, "%s",
                 "tinycnn-pending");
        pending.manifest.manifest.model_id = pending.manifest.model_id;
        ef_model_record_t pending_record;
        memset(&pending_record, 0, sizeof pending_record);
        pending_record.struct_size = sizeof pending_record;
        pending_record.struct_version = EF_MODEL_RECORD_VERSION;
        CHECK(ef_model_register(registry, &pending.manifest.manifest, &pending_record) == EF_OK);
        CHECK(pending_record.state == EF_MODEL_STATE_REGISTERED);
        ef_trust_verdict_report_t pending_verdict = reports[0];
        snprintf(pending_verdict.manifest_digest, sizeof pending_verdict.manifest_digest, "%s",
                 pending_record.manifest_digest);
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn-pending", 1, "fp32", NULL, &caps,
                                       &pending_verdict, &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_NOT_INSTALLED) != 0);
        CHECK(resolution.state == EF_MODEL_STATE_REGISTERED);
    }
    PASS_CASE("resolve_untrusted_digest_and_not_installed");

    /* 8. Stale capability snapshot is probe-needed and not selected. */
    {
        ef_runtime_capabilities_t stale_caps = caps;
        snprintf(stale_caps.runtime_version, sizeof stale_caps.runtime_version, "%s", "1.5.1");
        snprintf(stale_caps.build_id, sizeof stale_caps.build_id, "%s", "1.5.1+old");
        snprintf(stale_caps.report_version, sizeof stale_caps.report_version, "%s", "1.5.1+old");
        CHECK(ef_runtime_capabilities_finalize(&stale_caps) == EF_OK);
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &stale_caps,
                                       &reports[0], &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_PROBE_NEEDED);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_STALE_SNAPSHOT) != 0);
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &resolution, &predictor) ==
              EF_INVALID_STATE);
        CHECK(predictor == NULL);
        PASS_CASE("resolve_stale_snapshot_probe_needed");
    }

    /* 9. Missing / malformed arguments and malformed capability payload. */
    {
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &caps, NULL,
                                       &resolution) == EF_INVALID_ARGUMENT);
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", "not-hex", &caps,
                                       &reports[0], &resolution) == EF_INVALID_ARGUMENT);
        resolution_init(&resolution);
        ef_runtime_capabilities_t tampered = caps;
        snprintf(tampered.runtime_version, sizeof tampered.runtime_version, "%s", "9.9.9");
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, &tampered,
                                       &reports[0], &resolution) == EF_INVALID_ARGUMENT);
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "missing-model", 1, "fp32", NULL, &caps,
                                       &reports[0], &resolution) == EF_NOT_FOUND);
        CHECK(ef_runtime_predictor_create(engine, registry, NULL, NULL) == EF_INVALID_ARGUMENT);
        PASS_CASE("resolve_argument_errors");
    }

    /* 10. Runtime tensor contract must agree with pinned manifest contract. */
    {
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn-bad", 1, "fp32", NULL, &caps,
                                       &reports[2], &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_COMPATIBLE);
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &resolution, &predictor) ==
              EF_NOT_SUPPORTED);
        CHECK(predictor == NULL);
        CHECK(strstr(ef_last_error_message(), "tensor contract") != NULL);
        /* Adapter was closed cleanly; a valid creation still works afterwards. */
        ef_predictor_t* good = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &valid_resolution, &good) == EF_OK);
        CHECK(good != NULL);
        ef_predictor_destroy(good);
        PASS_CASE("adapter_manifest_disagreement");
    }

    /* 11. Stale/changed pin is rejected at predictor create. */
    {
        ef_runtime_resolution_t changed = valid_resolution;
        snprintf(changed.artifact_sha256, sizeof changed.artifact_sha256, "%s",
                 "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &changed, &predictor) == EF_STALE);
        CHECK(predictor == NULL);
        changed = valid_resolution;
        snprintf(changed.manifest_digest, sizeof changed.manifest_digest, "%s",
                 "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
        CHECK(ef_runtime_predictor_create(engine, registry, &changed, &predictor) == EF_STALE);
        CHECK(predictor == NULL);
        changed = valid_resolution;
        snprintf(changed.model_id, sizeof changed.model_id, "%s", "gone-model");
        CHECK(ef_runtime_predictor_create(engine, registry, &changed, &predictor) == EF_NOT_FOUND);
        CHECK(predictor == NULL);
        PASS_CASE("predictor_stale_pin_rejected");
    }

    /* 12. Missing artifact blob is an explicit rejection. */
    {
        char missing_root[512];
        snprintf(missing_root, sizeof missing_root, "%s/registry-missing", base);
        ef_model_registry_config_t missing_config = {
            sizeof missing_config, EF_MODEL_REGISTRY_CONFIG_VERSION, missing_root, 0, 0};
        ef_model_registry_t* missing_registry = NULL;
        CHECK(ef_model_registry_create(&missing_config, &missing_registry) == EF_OK);
        char trust_root[512];
        snprintf(trust_root, sizeof trust_root, "%s/trust-missing", base);
        ef_trust_store_t* missing_store = make_store(trust_root, holds[0].fixture->publisher_id);
        CHECK(missing_store != NULL);
        ef_trust_verdict_report_t verdict;
        memset(&verdict, 0, sizeof verdict);
        verdict.struct_size = sizeof verdict;
        verdict.struct_version = EF_TRUST_VERDICT_VERSION;
        ef_model_record_t record;
        memset(&record, 0, sizeof record);
        record.struct_size = sizeof record;
        record.struct_version = EF_MODEL_RECORD_VERSION;
        CHECK(ef_model_import_signed(missing_registry, missing_store, &holds[0].signed_manifest,
                                     NULL, model_path, 0, 1700000000, &verdict, &record) == EF_OK);
        char blob_path[700];
        snprintf(blob_path, sizeof blob_path, "%s/blobs/%s", missing_root, M3_TINYCNN_SHA);
        CHECK(unlink(blob_path) == 0);
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(missing_registry, "tinycnn", 1, "fp32", NULL, &caps,
                                       &verdict, &resolution) == EF_OK);
        CHECK(resolution.verdict == EF_MODEL_VERDICT_INCOMPATIBLE);
        CHECK((resolution.reasons & EF_RUNTIME_REASON_ARTIFACT_MISSING) != 0);
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, missing_registry, &resolution, &predictor) ==
              EF_INVALID_STATE);
        CHECK(predictor == NULL);
        ef_model_registry_destroy(missing_registry);
        ef_trust_store_destroy(missing_store);
        PASS_CASE("resolve_missing_artifact_blob");
    }

    /* 13. Runtime provider unavailable: explicit, never permissive. */
    {
        CHECK(ef_test_clear_runtime_provider() == 0);
        ef_runtime_capabilities_t empty;
        caps_init(&empty);
        CHECK(ef_runtime_probe_capabilities(&empty) == EF_NOT_SUPPORTED);
        CHECK(ef_last_error_message()[0] != '\0');
        ef_runtime_resolution_t resolution;
        resolution_init(&resolution);
        CHECK(ef_runtime_resolve_model(registry, "tinycnn", 1, "fp32", NULL, NULL,
                                       &reports[0], &resolution) == EF_NOT_SUPPORTED);
        ef_predictor_t* predictor = NULL;
        CHECK(ef_runtime_predictor_create(engine, registry, &valid_resolution, &predictor) ==
              EF_NOT_SUPPORTED);
        CHECK(predictor == NULL);
        PASS_CASE("runtime_unavailable_explicit");
    }

    for (int i = 0; i < 3; ++i) ef_trust_store_destroy(stores[i]);
    ef_engine_destroy(engine);
    ef_model_registry_destroy(registry);
    free(input_data);
    free(expected_raw);
    printf("M3 ABI OK: runtime capability provenance, pinned resolution, real adapter predictor path passed\n");
    return 0;
}
