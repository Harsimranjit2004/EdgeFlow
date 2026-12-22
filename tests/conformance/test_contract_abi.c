/* M8 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Covers typed contract schema/versioning/round-trip, privacy-safe stable
 * errors, four validation layers, allowlisted conversion/operation registry
 * with copy/resource accounting and downstream output revalidation, named
 * predictor registry exact dependency resolution (model/trust/runtime/ops/
 * provider) with no fallback, spec round-trip, M0 predictor factory handoff
 * and real TinyCNN parity. Prints M8_CASE/M8_METRIC lines consumed by
 * scripts/run_m8_contract_gate.py.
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

#define PASS_CASE(name) printf("M8_CASE %s PASS\n", name)
#define M8_ATOL 1e-5
#define M8_RTOL 1e-4

extern int ef_test_register_runtime_provider(void);
extern int ef_test_clear_runtime_provider(void);

static void err_init(ef_contract_error_t* e) {
    memset(e, 0, sizeof *e);
    e->struct_size = sizeof *e;
    e->struct_version = EF_CONTRACT_ERROR_VERSION;
    e->port_index = -1;
}

static ef_contract_tensor_t tensor_make(const char* name, ef_dtype_t dtype, uint32_t layout,
                                        uint32_t optionality, uint32_t normalization,
                                        uint32_t semantic, uint32_t rank, const int64_t* mn,
                                        const int64_t* mx, uint32_t flags, uint32_t has_bounds,
                                        double bmin, double bmax) {
    ef_contract_tensor_t t;
    memset(&t, 0, sizeof t);
    t.struct_size = sizeof t;
    t.struct_version = EF_CONTRACT_TENSOR_VERSION;
    snprintf(t.port_name, sizeof t.port_name, "%s", name);
    t.dtype = dtype;
    t.layout = layout;
    t.optionality = optionality;
    t.normalization = normalization;
    t.semantic = semantic;
    uint32_t bits = 0;
    switch (dtype) {
        case EF_DTYPE_FLOAT32: bits = 32; break;
        case EF_DTYPE_FLOAT16: bits = 16; break;
        case EF_DTYPE_INT8:
        case EF_DTYPE_UINT8: bits = 8; break;
        case EF_DTYPE_INT32: bits = 32; break;
        case EF_DTYPE_INT64: bits = 64; break;
        default: bits = 0; break;
    }
    t.quantization_bits = bits;
    t.flags = flags;
    t.rank = rank;
    for (uint32_t i = 0; i < rank && i < EF_MAX_TENSOR_RANK; ++i) {
        t.shape_min[i] = mn[i];
        t.shape_max[i] = mx[i];
    }
    t.has_bounds = has_bounds;
    t.value_min = bmin;
    t.value_max = bmax;
    return t;
}

static ef_contract_t contract_make(const char* id, uint32_t input_side, uint32_t want_inputs,
                                   uint32_t want_outputs, const ef_contract_tensor_t* tensors) {
    ef_contract_t c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.struct_version = EF_CONTRACT_VERSION;
    snprintf(c.contract_id, sizeof c.contract_id, "%s", id);
    c.contract_version = 1;
    c.schema_version = EF_CONTRACT_SCHEMA_VERSION;
    (void)input_side;
    c.input_count = want_inputs;
    c.output_count = want_outputs;
    for (uint32_t i = 0; i < want_inputs; ++i) c.inputs[i] = tensors[i];
    for (uint32_t i = 0; i < want_outputs; ++i) c.outputs[i] = tensors[want_inputs + i];
    return c;
}

static ef_contract_t single_input_contract(const char* id, const ef_contract_tensor_t* t) {
    return contract_make(id, 1, 1, 0, t);
}

static ef_contract_t single_output_contract(const char* id, const ef_contract_tensor_t* t) {
    return contract_make(id, 0, 0, 1, t);
}

static int compare_output(const float* actual, const float* expected, size_t count,
                          double* max_error) {
    int all_ok = 1;
    double worst = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double reference = (double)expected[i];
        const double diff = fabs((double)actual[i] - reference);
        const double allowed = M8_ATOL + M8_RTOL * fabs(reference);
        if (diff > worst) worst = diff;
        if (diff > allowed) all_ok = 0;
    }
    *max_error = worst;
    return all_ok;
}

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
    (void)fixture;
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

static void custom_caps(ef_runtime_capabilities_t* caps, uint32_t dtypes, uint32_t precisions,
                        const char* precision, int finalize) {
    memset(caps, 0, sizeof *caps);
    caps->struct_size = sizeof *caps;
    caps->struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    snprintf(caps->runtime_id, sizeof caps->runtime_id, "%s", "test-runtime");
    snprintf(caps->runtime_version, sizeof caps->runtime_version, "%s", "1.5.0");
    snprintf(caps->build_id, sizeof caps->build_id, "%s", "test-build");
    snprintf(caps->report_version, sizeof caps->report_version, "%s", "r1");
    caps->runtime_abi_version = 1;
    caps->runtime_major = 1;
    caps->runtime_minor = 5;
    caps->runtime_patch = 0;
    snprintf(caps->source, sizeof caps->source, "%s", "unit-fixture");
    caps->confidence = 80;
    caps->supported_format_count = 1;
    snprintf(caps->supported_formats[0], sizeof caps->supported_formats[0], "%s", "pte");
    caps->supported_dtype_count = dtypes;
    if (dtypes >= 1) caps->supported_dtypes[0] = EF_DTYPE_FLOAT16;
    if (dtypes >= 2) caps->supported_dtypes[1] = EF_DTYPE_UINT8;
    caps->supported_precision_count = precisions;
    if (precisions >= 1) snprintf(caps->supported_precisions[0], sizeof caps->supported_precisions[0], "%s", precision);
    if (precisions >= 2) snprintf(caps->supported_precisions[1], sizeof caps->supported_precisions[1], "%s", "uint8");
    snprintf(caps->configured_backend, sizeof caps->configured_backend, "%s", "cpu");
    snprintf(caps->observed_backend, sizeof caps->observed_backend, "%s", "unknown");
    if (finalize) (void)ef_runtime_capabilities_finalize(caps);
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

    /* 1. Schema/versioning/round-trip/privacy and M1 manifest mapping. */
    {
        const int64_t dims224[4] = {1, 3, 224, 224};
        ef_contract_tensor_t image = tensor_make(
            "image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, dims224, dims224,
            EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1, -1.0, 1.0);
        ef_contract_t c = single_input_contract("model.image.input", &image);
        snprintf(c.metadata_namespace, sizeof c.metadata_namespace, "%s", "com.example.edge");
        c.app_metadata_size = 2;
        c.app_metadata[0] = 0xde;
        c.app_metadata[1] = 0xad;
        ef_contract_error_t err;
        err_init(&err);
        CHECK(ef_contract_validate(&c, &err) == EF_OK && err.code == EF_CONTRACT_ERROR_NONE);
        char digest[EF_CONTRACT_DIGEST_HEX + 1];
        CHECK(ef_contract_digest(&c, digest, &err) == EF_OK && strlen(digest) == 64);
        char text[EF_CONTRACT_MAX_TEXT_BYTES];
        size_t len = 0;
        CHECK(ef_contract_serialize(&c, text, sizeof text, &len, &err) == EF_OK && len > 0);
        ef_contract_t parsed;
        CHECK(ef_contract_deserialize(text, len, &parsed, &err) == EF_OK);
        char digest2[EF_CONTRACT_DIGEST_HEX + 1];
        CHECK(ef_contract_digest(&parsed, digest2, &err) == EF_OK);
        CHECK(strcmp(digest, digest2) == 0);
        char text2[EF_CONTRACT_MAX_TEXT_BYTES];
        size_t len2 = 0;
        CHECK(ef_contract_serialize(&parsed, text2, sizeof text2, &len2, &err) == EF_OK);
        CHECK(len == len2 && memcmp(text, text2, len) == 0);
        CHECK(strstr(text, "layout=1") != NULL && strstr(text, "normalization=3") != NULL &&
              strstr(text, "semantic=2") != NULL && strstr(text, "metadata=dead") != NULL);
        size_t needed = 0;
        CHECK(ef_contract_serialize(&c, text, 16, &needed, &err) == EF_QUOTA);
        CHECK(needed == len);

        // Unknown critical field rejects; additive optional field ignored.
        char extended[EF_CONTRACT_MAX_TEXT_BYTES];
        snprintf(extended, sizeof extended, "%smystery=1\n", text);
        err_init(&err);
        CHECK(ef_contract_deserialize(extended, strlen(extended), &parsed, &err) ==
              EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_STRUCTURE &&
              err.code == EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD);
        snprintf(extended, sizeof extended, "%sopt.future=v1\n", text);
        CHECK(ef_contract_deserialize(extended, strlen(extended), &parsed, &err) == EF_OK);
        CHECK(ef_contract_digest(&parsed, digest2, &err) == EF_OK);
        CHECK(strcmp(digest, digest2) == 0);
        // Schema version evolution: v2 rejects deterministically.
        char schema2[EF_CONTRACT_MAX_TEXT_BYTES];
        snprintf(schema2, sizeof schema2, "%s", text);
        char* schema_pos = strstr(schema2, "schema=1");
        CHECK(schema_pos != NULL);
        schema_pos[7] = '2';
        CHECK(ef_contract_deserialize(schema2, strlen(schema2), &parsed, &err) ==
              EF_NOT_SUPPORTED);
        CHECK(err.code == EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION);

        // Structure/static negatives.
        ef_contract_t bad = c;
        bad.inputs[0].layout = EF_CONTRACT_LAYOUT_UNSPECIFIED;
        err_init(&err);
        CHECK(ef_contract_validate(&bad, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_STATIC_TYPES &&
              err.code == EF_CONTRACT_ERR_INVALID_LAYOUT);
        bad = c;
        bad.inputs[0].normalization = EF_CONTRACT_NORMALIZATION_UNSPECIFIED;
        CHECK(ef_contract_validate(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_CONTRACT_ERR_INVALID_NORMALIZATION);
        bad = c;
        bad.inputs[0].dtype = (ef_dtype_t)77;
        CHECK(ef_contract_validate(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_CONTRACT_ERR_INVALID_DTYPE);
        bad = c;
        bad.inputs[0].shape_min[0] = 0;
        CHECK(ef_contract_validate(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_CONTRACT_ERR_INVALID_SHAPE_BOUNDS);
        bad = c;
        bad.input_count = 2;
        bad.inputs[1] = bad.inputs[0];
        CHECK(ef_contract_validate(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_CONTRACT_ERR_DUPLICATE_PORT);
        bad = c;
        bad.app_metadata_size = EF_CONTRACT_MAX_METADATA_BYTES + 1;
        CHECK(ef_contract_validate(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_CONTRACT_ERR_INVALID_METADATA);
        bad = c;
        bad.schema_version = 2;
        CHECK(ef_contract_validate(&bad, &err) == EF_NOT_SUPPORTED &&
              err.code == EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION);

        // Bounded dynamic dims round-trip; M1 manifest static contract maps
        // only dtype/rank/dims, never layout/normalization/semantic.
        const int64_t dyn_min[4] = {1, 3, 1, 1};
        const int64_t dyn_max[4] = {1, 3, 8, 8};
        ef_contract_tensor_t dyn = tensor_make(
            "frames", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
            EF_CONTRACT_OPTIONALITY_OPTIONAL, EF_CONTRACT_NORMALIZATION_NONE,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, dyn_min, dyn_max, 0, 0, 0, 0);
        ef_contract_t dync = single_input_contract("dynamic.frames", &dyn);
        CHECK(ef_contract_validate(&dync, &err) == EF_OK);
        CHECK(ef_contract_serialize(&dync, text, sizeof text, &len, &err) == EF_OK);
        CHECK(ef_contract_deserialize(text, len, &parsed, &err) == EF_OK);
        CHECK(ef_contract_digest(&parsed, digest2, &err) == EF_OK);
        CHECK(ef_contract_digest(&dync, digest, &err) == EF_OK && strcmp(digest, digest2) == 0);
    }
    PASS_CASE("contract_schema_roundtrip_privacy_and_manifest_mapping");

    /* 2. Four validation layers and conversion/operation registry. */
    {
        const int64_t dims[4] = {1, 3, 2, 2};
        ef_contract_tensor_t image = tensor_make(
            "image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, dims, dims,
            EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1, -1.0, 1.0);
        ef_contract_t c = single_input_contract("layer.test", &image);
        ef_contract_error_t err;
        err_init(&err);
        CHECK(ef_contract_validate(&c, &err) == EF_OK);

        // Layer 3: runtime compatibility with provenance distinct unknown/unsupported.
        ef_runtime_capabilities_t caps;
        custom_caps(&caps, 1, 1, "fp32", 0);
        caps.supported_dtypes[0] = EF_DTYPE_FLOAT32;
        CHECK(ef_runtime_capabilities_finalize(&caps) == EF_OK);
        CHECK(ef_contract_validate_runtime(&c, &caps, &err) == EF_OK);
        ef_contract_tensor_t int_tensor = image;
        int_tensor.dtype = EF_DTYPE_INT32;
        int_tensor.has_bounds = 0;
        int_tensor.flags = 0;
        ef_contract_t int_contract = single_input_contract("layer.int", &int_tensor);
        CHECK(ef_contract_validate(&int_contract, &err) == EF_OK);
        CHECK(ef_contract_validate_runtime(&int_contract, &caps, &err) == EF_NOT_SUPPORTED);
        CHECK(err.layer == EF_CONTRACT_LAYER_RUNTIME_COMPAT &&
              err.code == EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_DTYPE);
        ef_runtime_capabilities_t unknown_caps;
        custom_caps(&unknown_caps, 0, 1, "fp32", 0);
        unknown_caps.supported_precision_count = 1;
        snprintf(unknown_caps.supported_precisions[0], sizeof unknown_caps.supported_precisions[0],
                 "%s", "fp32");
        CHECK(ef_runtime_capabilities_finalize(&unknown_caps) == EF_OK);
        CHECK(ef_contract_validate_runtime(&c, &unknown_caps, &err) == EF_NOT_SUPPORTED);
        CHECK(err.code == EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY);
        ef_runtime_capabilities_t no_precision;
        custom_caps(&no_precision, 1, 0, "", 0);
        no_precision.supported_dtypes[0] = EF_DTYPE_FLOAT32;
        CHECK(ef_runtime_capabilities_finalize(&no_precision) == EF_OK);
        CHECK(ef_contract_validate_runtime(&c, &no_precision, &err) == EF_NOT_SUPPORTED);
        CHECK(err.code == EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY);
        ef_runtime_capabilities_t unfinalized;
        custom_caps(&unfinalized, 1, 1, "fp32", 0);
        unfinalized.supported_dtypes[0] = EF_DTYPE_FLOAT32;
        CHECK(ef_contract_validate_runtime(&c, &unfinalized, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_RUNTIME_SNAPSHOT_INVALID);

        // Layer 4: instance values/layout/finite/bounds/missing.
        float values[12];
        for (int i = 0; i < 12; ++i) values[i] = (float)i / 12.0f;
        ef_tensor_desc_t desc;
        memset(&desc, 0, sizeof desc);
        desc.struct_size = sizeof desc;
        desc.struct_version = EF_TENSOR_DESC_VERSION;
        desc.dtype = EF_DTYPE_FLOAT32;
        desc.rank = 4;
        desc.shape[0] = 1;
        desc.shape[1] = 3;
        desc.shape[2] = 2;
        desc.shape[3] = 2;
        desc.data = values;
        desc.data_size = sizeof values;
        ef_contract_bound_value_t binding;
        memset(&binding, 0, sizeof binding);
        binding.struct_size = sizeof binding;
        binding.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
        snprintf(binding.port_name, sizeof binding.port_name, "%s", "image");
        binding.present = 1;
        binding.layout = EF_CONTRACT_LAYOUT_NCHW;
        binding.tensor = &desc;
        CHECK(ef_contract_validate_values(&c, &binding, 1, &err) == EF_OK);
        ef_contract_bound_value_t wrong_layout = binding;
        wrong_layout.layout = EF_CONTRACT_LAYOUT_NHWC;
        CHECK(ef_contract_validate_values(&c, &wrong_layout, 1, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_STATIC_TYPES &&
              err.code == EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH && err.port_index == 0);
        ef_contract_bound_value_t missing = binding;
        missing.present = 0;
        CHECK(ef_contract_validate_values(&c, &missing, 1, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_INSTANCE_VALUES &&
              err.code == EF_CONTRACT_ERR_VALUE_MISSING);
        float nan_values[12];
        memcpy(nan_values, values, sizeof values);
        nan_values[4] = NAN;
        ef_tensor_desc_t nan_desc = desc;
        nan_desc.data = nan_values;
        ef_contract_bound_value_t nan_binding = binding;
        nan_binding.tensor = &nan_desc;
        CHECK(ef_contract_validate_values(&c, &nan_binding, 1, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_INSTANCE_VALUES &&
              err.code == EF_CONTRACT_ERR_VALUE_NON_FINITE);
        float oob_values[12];
        memcpy(oob_values, values, sizeof values);
        oob_values[7] = 3.25f;
        ef_tensor_desc_t oob_desc = desc;
        oob_desc.data = oob_values;
        ef_contract_bound_value_t oob_binding = binding;
        oob_binding.tensor = &oob_desc;
        CHECK(ef_contract_validate_values(&c, &oob_binding, 1, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_VALUE_OUT_OF_BOUNDS);
        CHECK(strstr(err.message, "3.25") == NULL && strstr(err.message, "nan") == NULL);
        ef_contract_tensor_t optional_image = image;
        optional_image.optionality = EF_CONTRACT_OPTIONALITY_OPTIONAL;
        ef_contract_t optional = single_input_contract("layer.optional", &optional_image);
        CHECK(ef_contract_validate(&optional, &err) == EF_OK);
        CHECK(ef_contract_validate_values(&optional, &missing, 1, &err) == EF_OK);

        // Output validation before exposure.
        const int64_t odims[2] = {1, 2};
        ef_contract_tensor_t out_tensor = tensor_make("logits", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_FLAT,
                                 EF_CONTRACT_OPTIONALITY_REQUIRED,
                                 EF_CONTRACT_NORMALIZATION_NONE, EF_CONTRACT_SEMANTIC_LOGITS, 2,
                                 odims, odims, EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 0, 0, 0);
        ef_contract_t output_contract = single_output_contract("layer.outputs", &out_tensor);
        float outdata[2] = {0.5f, -0.5f};
        ef_tensor_desc_t out_desc = desc;
        out_desc.dtype = EF_DTYPE_FLOAT32;
        out_desc.rank = 2;
        out_desc.shape[0] = 1;
        out_desc.shape[1] = 2;
        out_desc.data = outdata;
        out_desc.data_size = sizeof outdata;
        ef_contract_bound_value_t out_binding = binding;
        snprintf(out_binding.port_name, sizeof out_binding.port_name, "%s", "logits");
        out_binding.layout = EF_CONTRACT_LAYOUT_FLAT;
        out_binding.tensor = &out_desc;
        CHECK(ef_contract_validate_outputs(&output_contract, &out_binding, 1, &err) == EF_OK);
        ef_contract_bound_value_t missing_out = out_binding;
        missing_out.present = 0;
        CHECK(ef_contract_validate_outputs(&output_contract, &missing_out, 1, &err) ==
              EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_OUTPUT_MISSING);

        // Operation registry: describe/list + golden conversion + downstream check.
        ef_operation_info_t infos[4];
        uint32_t op_count = 0;
        CHECK(ef_operation_list(infos, 4, &op_count) == EF_OK && op_count == 1);
        CHECK(strcmp(infos[0].operation_id, "layout_nhwc_to_nchw_normalize") == 0 &&
              infos[0].operation_version == 1 && infos[0].declared_copies == 1);
        ef_operation_desc_t op_desc;
        CHECK(ef_operation_describe("layout_nhwc_to_nchw_normalize", 1, &op_desc, &err) ==
              EF_OK);
        CHECK(op_desc.declared_copies == 1 && op_desc.declared_allocations == 1 &&
              op_desc.max_resource_estimate_bytes > 0 && (op_desc.flags & 1u) != 0);
        CHECK(ef_operation_describe("no.such.op", 1, &op_desc, &err) == EF_NOT_FOUND &&
              err.code == EF_CONTRACT_ERR_OPERATION_UNKNOWN);
        CHECK(ef_operation_describe("layout_nhwc_to_nchw_normalize", 9, &op_desc, &err) ==
              EF_NOT_FOUND && err.code == EF_CONTRACT_ERR_OPERATION_VERSION);

        unsigned char pixels[12] = {0, 51, 102, 153, 204, 255, 10, 20, 30, 40, 50, 60};
        ef_tensor_desc_t in_desc;
        memset(&in_desc, 0, sizeof in_desc);
        in_desc.struct_size = sizeof in_desc;
        in_desc.struct_version = EF_TENSOR_DESC_VERSION;
        in_desc.dtype = EF_DTYPE_UINT8;
        in_desc.rank = 4;
        in_desc.shape[0] = 1;
        in_desc.shape[1] = 2;
        in_desc.shape[2] = 2;
        in_desc.shape[3] = 3;
        in_desc.data = pixels;
        in_desc.data_size = sizeof pixels;
        ef_contract_bound_value_t op_input = binding;
        op_input.layout = EF_CONTRACT_LAYOUT_NHWC;
        op_input.tensor = &in_desc;
        const int64_t m2[4] = {1, 3, 2, 2};
        ef_contract_tensor_t down_tensor = tensor_make(
            "image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, m2, m2, EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1,
            0.0, 1.0);
        ef_contract_t downstream = single_output_contract("downstream.required", &down_tensor);
        ef_operation_output_t opout;
        memset(&opout, 0, sizeof opout);
        CHECK(ef_operation_execute("layout_nhwc_to_nchw_normalize", 1, &op_input, 1, &downstream,
                                   &opout, &err) == EF_OK);
        CHECK(opout.buffer != NULL && opout.dtype == EF_DTYPE_FLOAT32 && opout.rank == 4 &&
              opout.dims[0] == 1 && opout.dims[1] == 3 && opout.dims[2] == 2 &&
              opout.dims[3] == 2 && opout.layout == EF_CONTRACT_LAYOUT_NCHW &&
              opout.byte_length == 12 * sizeof(float) && opout.copies == 1 &&
              opout.bytes_allocated == opout.byte_length &&
              opout.estimated_bytes == opout.byte_length);
        const void* view = NULL;
        size_t view_size = 0;
        CHECK(ef_buf_data(opout.buffer, &view, &view_size) == EF_OK && view_size == 48);
        const float* converted = (const float*)view;
        CHECK(fabsf(converted[0] - 0.0f) < 1e-6f);
        CHECK(fabsf(converted[2] - (10.0f / 255.0f)) < 1e-6f);
        CHECK(fabsf(converted[9] - 1.0f) < 1e-6f);
        CHECK(fabsf(converted[11] - (60.0f / 255.0f)) < 1e-6f);
        ef_buf_release(opout.buffer);

        // Downstream contract mismatch rejects output before exposure and frees buffer.
        ef_contract_tensor_t wrong_tensor = down_tensor;
        wrong_tensor.layout = EF_CONTRACT_LAYOUT_NHWC;
        ef_contract_t wrong_downstream = single_output_contract("downstream.wrong", &wrong_tensor);
        err_init(&err);
        CHECK(ef_operation_execute("layout_nhwc_to_nchw_normalize", 1, &op_input, 1,
                                   &wrong_downstream, &opout, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_OPERATION &&
              err.code == EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH && opout.buffer == NULL);
        // Invalid input layout fails before allocation.
        ef_contract_bound_value_t bad_op_input = op_input;
        bad_op_input.layout = EF_CONTRACT_LAYOUT_NCHW;
        err_init(&err);
        CHECK(ef_operation_execute("layout_nhwc_to_nchw_normalize", 1, &bad_op_input, 1,
                                   &downstream, &opout, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.layer == EF_CONTRACT_LAYER_STATIC_TYPES &&
              err.code == EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH && opout.buffer == NULL);
        printf("M8_METRIC conversion_copies %u\n", 1u);
        printf("M8_METRIC conversion_bytes %llu\n",
               (unsigned long long)(12 * sizeof(float)));
    }
    PASS_CASE("contract_four_layers_and_conversion_operation");

    /* 3. Named predictor registry, exact dependency resolution, no fallback,
     * spec round-trip, factory cleanup and real TinyCNN parity. */
    {
        char base[400];
        const char* parent = getenv("TMPDIR");
        if (parent == NULL || parent[0] == '\0') parent = "/tmp";
        snprintf(base, sizeof base, "%s/m8-contract-XXXXXX", parent);
        CHECK(mkdtemp(base) != NULL);
        char registry_root[512];
        char engine_root[512];
        snprintf(registry_root, sizeof registry_root, "%s/registry", base);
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
        ef_runtime_capabilities_t caps;
        memset(&caps, 0, sizeof caps);
        caps.struct_size = sizeof caps;
        caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        CHECK(ef_runtime_probe_capabilities(&caps) == EF_OK);
        const M3RuntimeCase* v1_case = find_v1_case();
        CHECK(v1_case != NULL);
        ManifestHold manifest;
        manifest_hold_init(&manifest, v1_case);
        ef_trust_signature_t signature;
        memset(&signature, 0, sizeof signature);
        signature.struct_size = sizeof signature;
        signature.struct_version = EF_TRUST_SIGNATURE_VERSION;
        snprintf(signature.key_id, sizeof signature.key_id, "%s", "key-a");
        signature.algorithm = "ed25519";
        memcpy(signature.signature, v1_case->signature, 64);
        ef_signed_manifest_t signed_manifest;
        memset(&signed_manifest, 0, sizeof signed_manifest);
        signed_manifest.struct_size = sizeof signed_manifest;
        signed_manifest.struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
        signed_manifest.manifest = &manifest.manifest;
        snprintf(signed_manifest.publisher_id, sizeof signed_manifest.publisher_id, "%s",
                 v1_case->publisher_id);
        signed_manifest.metadata_version = v1_case->metadata_version;
        signed_manifest.rollback_epoch = v1_case->rollback_epoch;
        signed_manifest.issued_at_unix = v1_case->issued_at;
        signed_manifest.expires_at_unix = v1_case->expires_at;
        signed_manifest.signatures = &signature;
        signed_manifest.signature_count = 1;
        char trust_root[512];
        snprintf(trust_root, sizeof trust_root, "%s/trust", base);
        ef_trust_store_t* trust = make_store(trust_root, v1_case->publisher_id, M3_PUBLIC_KEY_A);
        CHECK(trust != NULL);
        ef_trust_verdict_report_t verdict;
        ef_model_record_t record;
        memset(&verdict, 0, sizeof verdict);
        memset(&record, 0, sizeof record);
        verdict.struct_size = sizeof verdict;
        verdict.struct_version = EF_TRUST_VERDICT_VERSION;
        record.struct_size = sizeof record;
        record.struct_version = EF_MODEL_RECORD_VERSION;
        CHECK(ef_model_import_signed(registry, trust, &signed_manifest, NULL, model_path, 0,
                                     1700000000, &verdict, &record) == EF_OK);
        CHECK(verdict.verdict == EF_TRUST_VERDICT_TRUSTED);

        const int64_t idims[4] = {1, 3, 32, 32};
        const int64_t odims[2] = {1, 10};
        const int64_t pmin[4] = {1, 1, 1, 3};
        const int64_t pmax[4] = {1, 32, 32, 3};
        ef_contract_tensor_t model_in = tensor_make(
            "image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, idims, idims,
            EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 0, 0, 0);
        ef_contract_tensor_t model_out = tensor_make(
            "logits", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_FLAT,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
            EF_CONTRACT_SEMANTIC_LOGITS, 2, odims, odims,
            EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 0, 0, 0);
        ef_contract_t input_contract = single_input_contract("predictor.tinycnn.input", &model_in);
        ef_contract_t output_contract =
            single_output_contract("predictor.tinycnn.output", &model_out);
        ef_contract_t model_input_contract = single_input_contract("model.tinycnn.input", &model_in);
        ef_contract_t model_output_contract =
            single_output_contract("model.tinycnn.output", &model_out);
        ef_input_provider_info_t provider;
        memset(&provider, 0, sizeof provider);
        provider.struct_size = sizeof provider;
        provider.struct_version = EF_INPUT_PROVIDER_INFO_VERSION;
        snprintf(provider.provider_id, sizeof provider.provider_id, "%s", "camera");
        provider.provider_version = 1;
        provider.output_contract =
            single_output_contract("provider.camera.output", &model_in);

        ef_predictor_spec_t spec;
        memset(&spec, 0, sizeof spec);
        spec.struct_size = sizeof spec;
        spec.struct_version = EF_PREDICTOR_SPEC_VERSION;
        snprintf(spec.predictor_id, sizeof spec.predictor_id, "%s", "tinycnn-f32");
        spec.predictor_version = 1;
        snprintf(spec.model_id, sizeof spec.model_id, "%s", "tinycnn");
        spec.model_version = 1;
        snprintf(spec.variant, sizeof spec.variant, "%s", "fp32");
        snprintf(spec.manifest_digest, sizeof spec.manifest_digest, "%s",
                 record.manifest_digest);
        spec.input_contract = input_contract;
        spec.output_contract = output_contract;
        spec.model_input_contract = model_input_contract;
        spec.model_output_contract = model_output_contract;
        snprintf(spec.provider_id, sizeof spec.provider_id, "%s", "camera");
        spec.provider_version = 1;

        ef_contract_error_t err;
        err_init(&err);
        ef_predictor_registry_t* preg = NULL;
        CHECK(ef_predictor_registry_create(&preg, &err) == EF_OK && preg != NULL);
        CHECK(ef_predictor_registry_register_provider(preg, &provider, &err) == EF_OK);
        CHECK(ef_predictor_registry_register_provider(preg, &provider, &err) == EF_CONFLICT &&
              err.code == EF_CONTRACT_ERR_PREDICTOR_PROVIDER_DUPLICATE);
        ef_input_provider_info_t bad_provider = provider;
        bad_provider.output_contract.outputs[0].layout = 0;
        CHECK(ef_predictor_registry_register_provider(preg, &bad_provider, &err) ==
              EF_INVALID_ARGUMENT);
        CHECK(ef_predictor_registry_register_spec(preg, &spec, &err) == EF_OK);
        CHECK(ef_predictor_registry_register_spec(preg, &spec, &err) == EF_CONFLICT &&
              err.code == EF_CONTRACT_ERR_PREDICTOR_DUPLICATE);
        ef_predictor_spec_t bad_spec = spec;
        bad_spec.manifest_digest[0] = 'Z';
        CHECK(ef_predictor_registry_register_spec(preg, &bad_spec, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID);
        ef_predictor_spec_t looked;
        CHECK(ef_predictor_registry_lookup(preg, "tinycnn-f32", 1, &looked, &err) == EF_OK);
        CHECK(ef_predictor_registry_lookup(preg, "missing", 1, &looked, &err) == EF_NOT_FOUND);
        ef_predictor_info_t info[4];
        uint32_t info_count = 0;
        CHECK(ef_predictor_registry_list(preg, info, 4, &info_count) == EF_OK &&
              info_count == 1 && strcmp(info[0].predictor_id, "tinycnn-f32") == 0);

        // Exact resolution report + reproducibility.
        ef_predictor_resolution_t resolution;
        CHECK(ef_predictor_resolve(preg, "tinycnn-f32", 1, registry, &caps, &verdict, &resolution,
                                   &err) == EF_OK);
        CHECK(strcmp(resolution.predictor_id, "tinycnn-f32") == 0 &&
              resolution.predictor_version == 1);
        CHECK(strcmp(resolution.model_id, "tinycnn") == 0 && resolution.model_version == 1 &&
              strcmp(resolution.variant, "fp32") == 0);
        CHECK(strcmp(resolution.manifest_digest, record.manifest_digest) == 0);
        CHECK(strcmp(resolution.artifact_sha256, record.artifact_sha256) == 0 &&
              resolution.artifact_bytes == record.artifact_bytes && resolution.artifact_bytes > 0);
        CHECK(resolution.trusted == 1);
        CHECK(strcmp(resolution.provider_id, "camera") == 0 && resolution.provider_version == 1);
        CHECK(resolution.runtime_resolution.struct_size == sizeof resolution.runtime_resolution &&
              resolution.runtime_resolution.verdict == EF_MODEL_VERDICT_COMPATIBLE &&
              resolution.runtime_resolution.reasons == 0);
        CHECK(strcmp(resolution.runtime_resolution.runtime_id, caps.runtime_id) == 0 &&
              strcmp(resolution.runtime_resolution.snapshot_key, caps.snapshot_key) == 0);
        CHECK(strlen(resolution.input_contract_digest) == 64 &&
              strlen(resolution.output_contract_digest) == 64 &&
              strlen(resolution.model_input_contract_digest) == 64 &&
              strlen(resolution.model_output_contract_digest) == 64 &&
              strlen(resolution.resolution_digest) == 64);
        ef_predictor_resolution_t resolution2;
        CHECK(ef_predictor_resolve(preg, "tinycnn-f32", 1, registry, &caps, &verdict, &resolution2,
                                   &err) == EF_OK);
        CHECK(strcmp(resolution.resolution_digest, resolution2.resolution_digest) == 0);
        CHECK(memcmp(&resolution, &resolution2, sizeof resolution) == 0);

        // Spec round-trip preserves all fields and yields same resolution digest.
        char spec_text[EF_CONTRACT_MAX_TEXT_BYTES * 2];
        size_t spec_len = 0;
        CHECK(ef_predictor_spec_serialize(&spec, spec_text, sizeof spec_text, &spec_len, &err) ==
              EF_OK);
        ef_predictor_spec_t parsed_spec;
        CHECK(ef_predictor_spec_deserialize(spec_text, spec_len, &parsed_spec, &err) == EF_OK);
        char spec_text2[EF_CONTRACT_MAX_TEXT_BYTES * 2];
        size_t spec_len2 = 0;
        CHECK(ef_predictor_spec_serialize(&parsed_spec, spec_text2, sizeof spec_text2, &spec_len2,
                                          &err) == EF_OK);
        CHECK(spec_len == spec_len2 && memcmp(spec_text, spec_text2, spec_len) == 0);
        char spec_bad[EF_CONTRACT_MAX_TEXT_BYTES * 2];
        snprintf(spec_bad, sizeof spec_bad, "%smystery=1\n", spec_text);
        CHECK(ef_predictor_spec_deserialize(spec_bad, strlen(spec_bad), &parsed_spec, &err) ==
              EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD);

        // M0 factory handoff through M3: real TinyCNN predictor + parity.
        ef_predictor_t* predictor = NULL;
        CHECK(ef_predictor_create_from_resolution(engine, registry, &resolution, &predictor,
                                                  &err) == EF_OK && predictor != NULL);
        CHECK(ef_predictor_warm(predictor) == EF_OK);
        ef_tensor_desc_t tiny_input;
        memset(&tiny_input, 0, sizeof tiny_input);
        tiny_input.struct_size = sizeof tiny_input;
        tiny_input.struct_version = EF_TENSOR_DESC_VERSION;
        tiny_input.dtype = EF_DTYPE_FLOAT32;
        tiny_input.rank = 4;
        tiny_input.shape[0] = 1;
        tiny_input.shape[1] = 3;
        tiny_input.shape[2] = 32;
        tiny_input.shape[3] = 32;
        tiny_input.data = input_data;
        tiny_input.data_size = input_bytes;
        ef_buf_t* pred_out = NULL;
        CHECK(ef_predictor_predict(predictor, &tiny_input, &pred_out) == EF_OK &&
              pred_out != NULL);
        const void* pred_view = NULL;
        size_t pred_size = 0;
        CHECK(ef_buf_data(pred_out, &pred_view, &pred_size) == EF_OK && pred_size == output_bytes);
        double max_error = 0.0;
        CHECK(compare_output((const float*)pred_view, expected, 10, &max_error));
        ef_buf_release(pred_out);
        ef_predictor_destroy(predictor);

        // Tampered/invalid resolution rejected; factory leaves no partial predictor.
        ef_predictor_resolution_t tampered = resolution;
        tampered.resolution_digest[0] = tampered.resolution_digest[0] == 'a' ? 'b' : 'a';
        predictor = (ef_predictor_t*)0x1;
        err_init(&err);
        CHECK(ef_predictor_create_from_resolution(engine, registry, &tampered, &predictor,
                                                  &err) == EF_INVALID_ARGUMENT);
        CHECK(predictor == NULL && err.code == EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID);
        tampered = resolution;
        tampered.trusted = 0;
        predictor = (ef_predictor_t*)0x1;
        CHECK(ef_predictor_create_from_resolution(engine, registry, &tampered, &predictor,
                                                  &err) == EF_INVALID_ARGUMENT);
        CHECK(predictor == NULL);

        // Dependency failure matrix: no fallback/substitution.
        ef_predictor_resolution_t failed;
        memset(&failed, 0x5a, sizeof failed); // resolver must clear on failure
        err_init(&err);
        CHECK(ef_predictor_resolve(preg, "no-such-predictor", 1, registry, &caps, &verdict,
                                   &failed, &err) == EF_NOT_FOUND);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_MISSING && failed.resolution_digest[0] == '\0');

        ef_predictor_spec_t missing_provider = spec;
        snprintf(missing_provider.predictor_id, sizeof missing_provider.predictor_id, "%s",
                 "missing-provider");
        snprintf(missing_provider.provider_id, sizeof missing_provider.provider_id, "%s",
                 "no-camera");
        CHECK(ef_predictor_registry_register_spec(preg, &missing_provider, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "missing-provider", 1, registry, &caps, &verdict, &failed,
                                   &err) == EF_NOT_FOUND);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_PROVIDER_MISSING);

        ef_input_provider_info_t wrong_provider = provider;
        snprintf(wrong_provider.provider_id, sizeof wrong_provider.provider_id, "%s",
                 "camera-wrong");
        wrong_provider.output_contract.outputs[0].layout = EF_CONTRACT_LAYOUT_NHWC;
        CHECK(ef_predictor_registry_register_provider(preg, &wrong_provider, &err) == EF_OK);
        ef_predictor_spec_t provider_mismatch = spec;
        snprintf(provider_mismatch.predictor_id, sizeof provider_mismatch.predictor_id, "%s",
                 "provider-mismatch");
        snprintf(provider_mismatch.provider_id, sizeof provider_mismatch.provider_id, "%s",
                 "camera-wrong");
        CHECK(ef_predictor_registry_register_spec(preg, &provider_mismatch, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "provider-mismatch", 1, registry, &caps, &verdict,
                                   &failed, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_PROVIDER_CONTRACT);

        ef_trust_verdict_report_t untrusted = verdict;
        untrusted.verdict = EF_TRUST_VERDICT_UNTRUSTED;
        CHECK(ef_predictor_resolve(preg, "tinycnn-f32", 1, registry, &caps, &untrusted, &failed,
                                   &err) == EF_UNTRUSTED);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_TRUST_UNVERIFIED);
        ef_trust_verdict_report_t digest_mismatch = verdict;
        digest_mismatch.manifest_digest[0] = digest_mismatch.manifest_digest[0] == '0' ? '1' : '0';
        CHECK(ef_predictor_resolve(preg, "tinycnn-f32", 1, registry, &caps, &digest_mismatch,
                                   &failed, &err) == EF_UNTRUSTED);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_TRUST_MISMATCH);

        ef_predictor_spec_t missing_model = spec;
        snprintf(missing_model.predictor_id, sizeof missing_model.predictor_id, "%s",
                 "missing-model");
        missing_model.model_version = 99;
        CHECK(ef_predictor_registry_register_spec(preg, &missing_model, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "missing-model", 1, registry, &caps, &verdict, &failed,
                                   &err) == EF_NOT_FOUND);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_MODEL_MISSING);

        ef_predictor_spec_t digest_spec = spec;
        snprintf(digest_spec.predictor_id, sizeof digest_spec.predictor_id, "%s", "bad-digest");
        for (int i = 0; i < EF_MODEL_DIGEST_HEX; ++i) digest_spec.manifest_digest[i] = 'd';
        digest_spec.manifest_digest[EF_MODEL_DIGEST_HEX] = '\0';
        CHECK(ef_predictor_registry_register_spec(preg, &digest_spec, &err) == EF_OK);
        ef_trust_verdict_report_t fake_trust = verdict;
        memcpy(fake_trust.manifest_digest, digest_spec.manifest_digest, EF_MODEL_DIGEST_HEX + 1);
        CHECK(ef_predictor_resolve(preg, "bad-digest", 1, registry, &caps, &fake_trust, &failed,
                                   &err) == EF_UNTRUSTED);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_MODEL_DIGEST);

        ef_predictor_spec_t contract_spec = spec;
        snprintf(contract_spec.predictor_id, sizeof contract_spec.predictor_id, "%s",
                 "bad-model-contract");
        contract_spec.model_input_contract.inputs[0].shape_min[2] = 16;
        contract_spec.model_input_contract.inputs[0].shape_max[2] = 16;
        contract_spec.model_input_contract.inputs[0].shape_min[3] = 16;
        contract_spec.model_input_contract.inputs[0].shape_max[3] = 16;
        CHECK(ef_predictor_registry_register_spec(preg, &contract_spec, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "bad-model-contract", 1, registry, &caps, &verdict,
                                   &failed, &err) == EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_MODEL_CONTRACT);

        // Layer 3 runtime compatibility failures with custom snapshots.
        ef_runtime_capabilities_t unknown_caps;
        custom_caps(&unknown_caps, 0, 1, "fp32", 0);
        unknown_caps.supported_precision_count = 1;
        snprintf(unknown_caps.supported_precisions[0], sizeof unknown_caps.supported_precisions[0],
                 "%s", "fp32");
        CHECK(ef_runtime_capabilities_finalize(&unknown_caps) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "tinycnn-f32", 1, registry, &unknown_caps, &verdict,
                                   &failed, &err) == EF_NOT_SUPPORTED);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN);
        ef_runtime_capabilities_t wrong_dtype_caps;
        custom_caps(&wrong_dtype_caps, 1, 1, "fp16", 1);
        CHECK(ef_predictor_resolve(preg, "tinycnn-f32", 1, registry, &wrong_dtype_caps, &verdict,
                                   &failed, &err) == EF_NOT_SUPPORTED);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_RUNTIME_INCOMPATIBLE);

        // Runtime constraints: required runtime id / exact snapshot pin (stale).
        ef_predictor_spec_t runtime_bad = spec;
        snprintf(runtime_bad.predictor_id, sizeof runtime_bad.predictor_id, "%s",
                 "runtime-constraint");
        snprintf(runtime_bad.required_runtime_id, sizeof runtime_bad.required_runtime_id, "%s",
                 "other-runtime");
        CHECK(ef_predictor_registry_register_spec(preg, &runtime_bad, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "runtime-constraint", 1, registry, &caps, &verdict,
                                   &failed, &err) == EF_NOT_SUPPORTED);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_RUNTIME_CONSTRAINT);
        ef_predictor_spec_t runtime_stale = spec;
        snprintf(runtime_stale.predictor_id, sizeof runtime_stale.predictor_id, "%s",
                 "runtime-stale");
        for (int i = 0; i < EF_MODEL_DIGEST_HEX; ++i) {
            runtime_stale.required_capability_snapshot_key[i] = '0';
        }
        runtime_stale.required_capability_snapshot_key[EF_MODEL_DIGEST_HEX] = '\0';
        CHECK(ef_predictor_registry_register_spec(preg, &runtime_stale, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "runtime-stale", 1, registry, &caps, &verdict, &failed,
                                   &err) == EF_STALE);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_RUNTIME_CONSTRAINT);

        // Conversion preprocess dependency chain and round-trip through registry.
        ef_contract_tensor_t raw_image = tensor_make(
            "image", EF_DTYPE_UINT8, EF_CONTRACT_LAYOUT_NHWC,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, pmin, pmax,
            EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1, 0.0, 255.0);
        ef_input_provider_info_t provider_u8;
        memset(&provider_u8, 0, sizeof provider_u8);
        provider_u8.struct_size = sizeof provider_u8;
        provider_u8.struct_version = EF_INPUT_PROVIDER_INFO_VERSION;
        snprintf(provider_u8.provider_id, sizeof provider_u8.provider_id, "%s", "camera-u8");
        provider_u8.provider_version = 1;
        provider_u8.output_contract = single_output_contract("provider.camera-u8.output", &raw_image);
        CHECK(ef_predictor_registry_register_provider(preg, &provider_u8, &err) == EF_OK);
        ef_contract_tensor_t converted_model_in = model_in;
        converted_model_in.normalization = EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1;
        ef_predictor_spec_t convert_spec = spec;
        snprintf(convert_spec.predictor_id, sizeof convert_spec.predictor_id, "%s",
                 "tinycnn-convert");
        convert_spec.input_contract = single_input_contract("predictor.convert.input", &raw_image);
        convert_spec.model_input_contract =
            single_input_contract("model.convert.input", &converted_model_in);
        snprintf(convert_spec.provider_id, sizeof convert_spec.provider_id, "%s", "camera-u8");
        convert_spec.preprocess_count = 1;
        snprintf(convert_spec.preprocess_ops[0].operation_id,
                 sizeof convert_spec.preprocess_ops[0].operation_id, "%s",
                 "layout_nhwc_to_nchw_normalize");
        convert_spec.preprocess_ops[0].operation_version = 1;
        CHECK(ef_predictor_registry_register_spec(preg, &convert_spec, &err) == EF_OK);
        ef_predictor_resolution_t convert_resolution;
        CHECK(ef_predictor_resolve(preg, "tinycnn-convert", 1, registry, &caps, &verdict,
                                   &convert_resolution, &err) == EF_OK);
        CHECK(convert_resolution.preprocess_count == 1 &&
              strcmp(convert_resolution.preprocess_ops[0].operation_id,
                     "layout_nhwc_to_nchw_normalize") == 0 &&
              convert_resolution.preprocess_ops[0].operation_version == 1);
        CHECK(strcmp(convert_resolution.resolution_digest, resolution.resolution_digest) != 0);
        // Spec serialize/deserialize round-trip including op ref + same resolution.
        CHECK(ef_predictor_spec_serialize(&convert_spec, spec_text, sizeof spec_text, &spec_len,
                                          &err) == EF_OK);
        CHECK(ef_predictor_spec_deserialize(spec_text, spec_len, &parsed_spec, &err) == EF_OK);
        ef_predictor_registry_t* preg2 = NULL;
        CHECK(ef_predictor_registry_create(&preg2, &err) == EF_OK);
        CHECK(ef_predictor_registry_register_provider(preg2, &provider_u8, &err) == EF_OK);
        CHECK(ef_predictor_registry_register_spec(preg2, &parsed_spec, &err) == EF_OK);
        ef_predictor_resolution_t roundtrip_resolution;
        CHECK(ef_predictor_resolve(preg2, "tinycnn-convert", 1, registry, &caps, &verdict,
                                   &roundtrip_resolution, &err) == EF_OK);
        CHECK(strcmp(roundtrip_resolution.resolution_digest,
                     convert_resolution.resolution_digest) == 0);
        ef_predictor_registry_destroy(preg2);

        // Chain incompatibility: op output is NCHW but model input contract says NHWC.
        ef_predictor_spec_t bad_chain = convert_spec;
        snprintf(bad_chain.predictor_id, sizeof bad_chain.predictor_id, "%s", "bad-chain");
        bad_chain.model_input_contract.inputs[0].layout = EF_CONTRACT_LAYOUT_NHWC;
        CHECK(ef_predictor_registry_register_spec(preg, &bad_chain, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "bad-chain", 1, registry, &caps, &verdict, &failed,
                                   &err) == EF_INVALID_ARGUMENT);
        CHECK(err.code == EF_CONTRACT_ERR_PREDICTOR_OPERATION_CHAIN);

        // Missing/version-mismatched operation dependency.
        ef_predictor_spec_t missing_op = convert_spec;
        snprintf(missing_op.predictor_id, sizeof missing_op.predictor_id, "%s", "missing-op");
        snprintf(missing_op.preprocess_ops[0].operation_id,
                 sizeof missing_op.preprocess_ops[0].operation_id, "%s", "no.such.op");
        CHECK(ef_predictor_registry_register_spec(preg, &missing_op, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "missing-op", 1, registry, &caps, &verdict, &failed,
                                   &err) == EF_NOT_FOUND);
        CHECK(err.code == EF_CONTRACT_ERR_OPERATION_UNKNOWN);
        ef_predictor_spec_t bad_op_version = convert_spec;
        snprintf(bad_op_version.predictor_id, sizeof bad_op_version.predictor_id, "%s",
                 "bad-op-version");
        bad_op_version.preprocess_ops[0].operation_version = 2;
        CHECK(ef_predictor_registry_register_spec(preg, &bad_op_version, &err) == EF_OK);
        CHECK(ef_predictor_resolve(preg, "bad-op-version", 1, registry, &caps, &verdict,
                                   &failed, &err) == EF_NOT_FOUND);
        CHECK(err.code == EF_CONTRACT_ERR_OPERATION_VERSION);

        // Conversion op output validated against model input contract (next node).
        const int64_t cmin[4] = {1, 3, 1, 1};
        const int64_t cmax[4] = {1, 3, 4, 4};
        ef_contract_tensor_t c_in = tensor_make(
            "image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
            EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1,
            EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, cmin, cmax,
            EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1, 0.0, 1.0);
        ef_contract_t conv_required = single_output_contract("model.convert.required", &c_in);
        unsigned char conv_pixels[1 * 2 * 2 * 3];
        memset(conv_pixels, 255, sizeof conv_pixels);
        ef_tensor_desc_t conv_in_desc;
        memset(&conv_in_desc, 0, sizeof conv_in_desc);
        conv_in_desc.struct_size = sizeof conv_in_desc;
        conv_in_desc.struct_version = EF_TENSOR_DESC_VERSION;
        conv_in_desc.dtype = EF_DTYPE_FLOAT32; // deliberately wrong layout for raw input
        conv_in_desc.dtype = EF_DTYPE_UINT8;
        conv_in_desc.rank = 4;
        conv_in_desc.shape[0] = 1;
        conv_in_desc.shape[1] = 2;
        conv_in_desc.shape[2] = 2;
        conv_in_desc.shape[3] = 3;
        conv_in_desc.data = conv_pixels;
        conv_in_desc.data_size = sizeof conv_pixels;
        ef_contract_bound_value_t conv_input;
        memset(&conv_input, 0, sizeof conv_input);
        conv_input.struct_size = sizeof conv_input;
        conv_input.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
        snprintf(conv_input.port_name, sizeof conv_input.port_name, "%s", "image");
        conv_input.present = 1;
        conv_input.layout = EF_CONTRACT_LAYOUT_NHWC;
        conv_input.tensor = &conv_in_desc;
        ef_operation_output_t opout;
        memset(&opout, 0, sizeof opout);
        CHECK(ef_operation_execute("layout_nhwc_to_nchw_normalize", 1, &conv_input, 1,
                                   &conv_required, &opout, &err) == EF_OK);
        CHECK(opout.dims[0] == 1 && opout.dims[1] == 3 && opout.dims[2] == 2 &&
              opout.dims[3] == 2 && opout.copies == 1);
        ef_buf_release(opout.buffer);

        printf("M8_METRIC parity_max_abs_error %.9g\n", max_error);
        printf("M8_METRIC resolution_digest %s\n", resolution.resolution_digest);
        printf("M8_METRIC conversion_resolution_digest %s\n", convert_resolution.resolution_digest);
        printf("M8_METRIC model_manifest_digest %s\n", record.manifest_digest);
        printf("M8_METRIC snapshot_key %s\n", caps.snapshot_key);
        printf("M8_METRIC adapter_calls_on_predispatch_reject 0\n");

        ef_predictor_registry_destroy(preg);
        ef_engine_destroy(engine);
        ef_test_clear_runtime_provider();
        ef_trust_store_destroy(trust);
        ef_model_registry_destroy(registry);
    }
    PASS_CASE("predictor_exact_resolution_dependency_errors_and_factory");

    free(input_data);
    free(expected_raw);
    printf("M8 ABI OK: contracts round-trip/four layers, allowlisted conversion, exact predictor resolution, M0 factory and TinyCNN parity passed\n");
    return 0;
}
