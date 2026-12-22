// M8 host/core unit tests — typed contract schema/versioning, canonical
// serialization/deserialize round-trip, four validation layers, privacy-safe
// stable errors, allowlisted conversion/operation registry + copy/resource
// accounting, custom operation policy, and predictor spec serialization.
#include "contract/contract_engine.h"
#include "contract/predictor_registry.h"
#include "runtime/runtime_capabilities.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace edgeflow;
using namespace edgeflow::contract;
using namespace edgeflow::predictor;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

ef_contract_tensor_t tensor(const char* name, ef_dtype_t dtype, uint32_t layout,
                            uint32_t opt, uint32_t norm, uint32_t semantic, uint32_t rank,
                            const int64_t* mn, const int64_t* mx, uint32_t flags = 0,
                            uint32_t has_bounds = 0, double bmin = 0, double bmax = 0) {
    ef_contract_tensor_t t{};
    t.struct_size = sizeof t;
    t.struct_version = EF_CONTRACT_TENSOR_VERSION;
    std::snprintf(t.port_name, sizeof t.port_name, "%s", name);
    t.dtype = dtype;
    t.layout = layout;
    t.optionality = opt;
    t.normalization = norm;
    t.semantic = semantic;
    t.rank = rank;
    uint32_t bits = 0;
    switch (dtype) {
        case EF_DTYPE_FLOAT32: bits = 32; break;
        case EF_DTYPE_FLOAT16: bits = 16; break;
        case EF_DTYPE_INT8:
        case EF_DTYPE_UINT8: bits = 8; break;
        case EF_DTYPE_INT32: bits = 32; break;
        case EF_DTYPE_INT64: bits = 64; break;
        default: break;
    }
    t.quantization_bits = bits;
    t.flags = flags;
    if (mn != nullptr && mx != nullptr) {
        for (uint32_t i = 0; i < rank; ++i) {
            t.shape_min[i] = mn[i];
            t.shape_max[i] = mx[i];
        }
    }
    t.has_bounds = has_bounds;
    t.value_min = bmin;
    t.value_max = bmax;
    return t;
}

ef_contract_t contract_one(const char* id, bool input_side, const ef_contract_tensor_t& t,
                           const char* ns = "", const char* metadata_hex = "") {
    ef_contract_t c{};
    c.struct_size = sizeof c;
    c.struct_version = EF_CONTRACT_VERSION;
    std::snprintf(c.contract_id, sizeof c.contract_id, "%s", id);
    c.contract_version = 1;
    c.schema_version = EF_CONTRACT_SCHEMA_VERSION;
    if (input_side) {
        c.input_count = 1;
        c.inputs[0] = t;
    } else {
        c.output_count = 1;
        c.outputs[0] = t;
    }
    if (ns[0] != '\0') std::snprintf(c.metadata_namespace, sizeof c.metadata_namespace, "%s", ns);
    if (metadata_hex[0] != '\0') {
        const size_t len = std::strlen(metadata_hex) / 2;
        c.app_metadata_size = static_cast<uint32_t>(len);
        for (size_t i = 0; i < len; ++i) {
            unsigned int byte = 0;
            std::sscanf(metadata_hex + i * 2, "%2x", &byte);
            c.app_metadata[i] = static_cast<unsigned char>(byte);
        }
    }
    return c;
}

ef_contract_t two_port_contract() {
    const int64_t mn[4] = {1, 3, 2, 2};
    const int64_t mx[4] = {1, 3, 2, 2};
    ef_contract_t c{};
    c.struct_size = sizeof c;
    c.struct_version = EF_CONTRACT_VERSION;
    std::snprintf(c.contract_id, sizeof c.contract_id, "%s", "demo.model");
    c.contract_version = 1;
    c.schema_version = EF_CONTRACT_SCHEMA_VERSION;
    c.input_count = 1;
    c.output_count = 1;
    c.inputs[0] = tensor("image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
                         EF_CONTRACT_OPTIONALITY_REQUIRED,
                         EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1,
                         EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, mn, mx,
                         EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1, -1.0, 1.0);
    const int64_t odn[2] = {1, 2};
    const int64_t odx[2] = {1, 2};
    c.outputs[0] = tensor("embedding", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_FLAT,
                          EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
                          EF_CONTRACT_SEMANTIC_EMBEDDING, 2, odn, odx,
                          EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 0);
    return c;
}

ef_runtime_capabilities_t make_caps(uint32_t dtype_count, uint32_t precision_count,
                                    const char* precision, bool finalize) {
    ef_runtime_capabilities_t caps{};
    caps.struct_size = sizeof caps;
    caps.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    std::snprintf(caps.runtime_id, sizeof caps.runtime_id, "%s", "test-runtime");
    std::snprintf(caps.runtime_version, sizeof caps.runtime_version, "%s", "1.5.0");
    std::snprintf(caps.build_id, sizeof caps.build_id, "%s", "test-build");
    std::snprintf(caps.report_version, sizeof caps.report_version, "%s", "r1");
    caps.runtime_abi_version = 1;
    caps.runtime_major = 1;
    caps.runtime_minor = 5;
    caps.runtime_patch = 0;
    std::snprintf(caps.source, sizeof caps.source, "%s", "unit-fixture");
    caps.confidence = 80;
    caps.supported_format_count = 1;
    std::snprintf(caps.supported_formats[0], sizeof caps.supported_formats[0], "%s", "pte");
    caps.supported_dtype_count = dtype_count;
    if (dtype_count >= 1) caps.supported_dtypes[0] = EF_DTYPE_FLOAT32;
    if (dtype_count >= 2) caps.supported_dtypes[1] = EF_DTYPE_FLOAT16;
    caps.supported_precision_count = precision_count;
    if (precision_count >= 1) std::snprintf(caps.supported_precisions[0], sizeof caps.supported_precisions[0], "%s", precision);
    if (precision_count >= 2) std::snprintf(caps.supported_precisions[1], sizeof caps.supported_precisions[1], "%s", "fp16");
    for (uint32_t i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) caps.capability_state[i] = EF_CAPABILITY_UNKNOWN;
    std::snprintf(caps.configured_backend, sizeof caps.configured_backend, "%s", "cpu");
    std::snprintf(caps.observed_backend, sizeof caps.observed_backend, "%s", "unknown");
    if (finalize) {
        std::string err;
        (void)runtime::finalize_capabilities(&caps, &err);
    }
    return caps;
}

int test_schema_roundtrip_and_privacy() {
    ef_contract_error_t error;
    ef_contract_t c = two_port_contract();
    std::snprintf(c.metadata_namespace, sizeof c.metadata_namespace, "%s", "com.example.app");
    c.app_metadata_size = 3;
    c.app_metadata[0] = 0x01;
    c.app_metadata[1] = 0xab;
    c.app_metadata[2] = 0x00;
    CHECK(validate_contract(&c, &error) == EF_OK);
    const std::string digest = contract_digest_hex(c);
    CHECK(digest.size() == 64);
    char text[EF_CONTRACT_MAX_TEXT_BYTES];
    size_t len = 0;
    CHECK(serialize_contract(&c, text, sizeof text, &len, &error) == EF_OK);
    CHECK(len > 0 && std::strstr(text, "edgeflow.contract.v1") != nullptr);
    CHECK(std::strstr(text, "normalization=3") != nullptr); // explicit, not guessed
    CHECK(std::strstr(text, "metadata=01ab00") != nullptr);
    ef_contract_t parsed{};
    CHECK(deserialize_contract(text, len, &parsed, &error) == EF_OK);
    CHECK(std::memcmp(&parsed, &c, sizeof c) == 0);
    CHECK(contract_digest_hex(parsed) == digest);
    char text2[EF_CONTRACT_MAX_TEXT_BYTES];
    size_t len2 = 0;
    CHECK(serialize_contract(&parsed, text2, sizeof text2, &len2, &error) == EF_OK);
    CHECK(len == len2 && std::memcmp(text, text2, len) == 0);
    // Small buffer returns required length + EF_QUOTA.
    size_t needed = 0;
    ef_contract_error_t small_error;
    CHECK(serialize_contract(&c, text, 16, &needed, &small_error) == EF_QUOTA);
    CHECK(needed == len);

    // App metadata is preserved/bounded and cannot change tensor validation.
    ef_contract_t meta2 = c;
    meta2.app_metadata[1] = 0xcd;
    CHECK(validate_contract(&meta2, &error) == EF_OK);
    CHECK(contract_digest_hex(meta2) != digest);
    ef_contract_t badmeta = c;
    std::snprintf(badmeta.metadata_namespace, sizeof badmeta.metadata_namespace, "%s", "bad ns");
    CHECK(validate_contract(&badmeta, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.code == EF_CONTRACT_ERR_INVALID_METADATA);
    badmeta = c;
    badmeta.metadata_namespace[0] = '\0';
    CHECK(validate_contract(&badmeta, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_METADATA);
    badmeta = c;
    badmeta.app_metadata_size = EF_CONTRACT_MAX_METADATA_BYTES + 1;
    CHECK(validate_contract(&badmeta, &error) == EF_INVALID_ARGUMENT);

    // Schema version, unknown critical field, optional additive line.
    ef_contract_t bad = c;
    bad.schema_version = 2;
    CHECK(validate_contract(&bad, &error) == EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION && error.layer == EF_CONTRACT_LAYER_STRUCTURE);
    const std::string bad_line = std::string(text) + "mystery=1\n";
    CHECK(deserialize_contract(bad_line.c_str(), bad_line.size(), &parsed, &error) ==
          EF_INVALID_ARGUMENT);
    CHECK(error.code == EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD);
    const std::string opt_line = std::string(text) + "opt.future_field=abc\n";
    ef_contract_t with_opt{};
    CHECK(deserialize_contract(opt_line.c_str(), opt_line.size(), &with_opt, &error) == EF_OK);
    CHECK(contract_digest_hex(with_opt) == digest);
    const std::string schema2 = std::string(text);
    {
        std::string replacement = schema2;
        auto pos = replacement.find("schema=1");
        replacement.replace(pos, 8, "schema=2");
        CHECK(deserialize_contract(replacement.c_str(), replacement.size(), &parsed, &error) ==
              EF_NOT_SUPPORTED);
        CHECK(error.code == EF_CONTRACT_ERR_INVALID_SCHEMA_VERSION);
    }

    // Layer 1/2 negative matrix.
    bad = c;
    std::snprintf(bad.contract_id, sizeof bad.contract_id, "%s", "bad/id");
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_CONTRACT_ID);
    bad = c;
    bad.contract_version = 0;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_VERSION);
    bad = c;
    bad.flags = 1;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_FLAGS);
    bad = c;
    bad.input_count = 0;
    bad.output_count = 0;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_PORT_COUNT);
    bad = c;
    bad.output_count = 2;
    bad.outputs[1] = bad.outputs[0];
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_DUPLICATE_PORT);
    bad = c;
    std::snprintf(bad.inputs[0].port_name, sizeof bad.inputs[0].port_name, "%s", "im age");
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_PORT_NAME);
    bad = c;
    bad.inputs[0].flags = 0x80;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_FLAGS);

    bad = c;
    bad.inputs[0].dtype = static_cast<ef_dtype_t>(99);
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_DTYPE &&
          error.layer == EF_CONTRACT_LAYER_STATIC_TYPES);
    bad = c;
    bad.inputs[0].rank = 0;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_RANK);
    bad = c;
    bad.inputs[0].rank = EF_MAX_TENSOR_RANK + 1;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = c;
    bad.inputs[0].layout = EF_CONTRACT_LAYOUT_UNSPECIFIED;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_LAYOUT);
    bad = c;
    bad.inputs[0].normalization = EF_CONTRACT_NORMALIZATION_UNSPECIFIED;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_NORMALIZATION);
    bad = c;
    bad.inputs[0].semantic = EF_CONTRACT_SEMANTIC_UNSPECIFIED;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_SEMANTIC);
    bad = c;
    bad.inputs[0].optionality = EF_CONTRACT_OPTIONALITY_UNSPECIFIED;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_OPTIONALITY);
    bad = c;
    bad.inputs[0].quantization_bits = 16;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_PRECISION);
    bad = c;
    bad.inputs[0].shape_min[0] = 0; // unbounded/missing dynamic bound
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_SHAPE_BOUNDS);
    bad = c;
    bad.inputs[0].shape_min[0] = 4; // min > max 1
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = c;
    bad.inputs[0].shape_max[1] = EF_CONTRACT_MAX_DIMENSION + 1;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = c;
    bad.inputs[0].shape_max[0] = 2; // beyond rank slot
    bad.inputs[0].shape_max[4] = 9;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = c;
    bad.inputs[0].value_min = std::numeric_limits<double>::quiet_NaN();
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_BOUNDS);
    bad = c;
    bad.inputs[0].value_min = 2.0;
    bad.inputs[0].value_max = 1.0;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT);
    bad = c;
    bad.inputs[0].has_bounds = 1;
    bad.inputs[0].dtype = EF_DTYPE_FLOAT16;
    bad.inputs[0].quantization_bits = 16;
    bad.inputs[0].flags = 0;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_BOUNDS);
    bad.inputs[0].has_bounds = 0;
    bad.inputs[0].flags = EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE;
    CHECK(validate_contract(&bad, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_INVALID_FLAGS);
    // Bounded dynamic dims are supported and round-trip.
    ef_contract_t dynamic = c;
    dynamic.inputs[0].shape_min[2] = 1;
    dynamic.inputs[0].shape_min[3] = 1;
    dynamic.inputs[0].shape_max[2] = 8;
    dynamic.inputs[0].shape_max[3] = 8;
    CHECK(validate_contract(&dynamic, &error) == EF_OK);
    CHECK(serialize_contract(&dynamic, text, sizeof text, &len, &error) == EF_OK);
    CHECK(deserialize_contract(text, len, &parsed, &error) == EF_OK);
    CHECK(tensors_semantically_equal(dynamic.inputs[0], parsed.inputs[0]));

    // M1 manifest contract mapping: dtype/rank/dims only; semantics explicit.
    const uint32_t manifest_dims[4] = {1, 3, 2, 2};
    CHECK(tensor_matches_manifest_input(dynamic.inputs[0], EF_DTYPE_FLOAT32, 4, manifest_dims) == false);
    CHECK(tensor_matches_manifest_input(c.inputs[0], EF_DTYPE_FLOAT32, 4, manifest_dims));
    CHECK(!tensor_matches_manifest_input(c.inputs[0], EF_DTYPE_FLOAT16, 4, manifest_dims));
    ef_contract_t missing_semantics = c;
    missing_semantics.inputs[0].layout = 0; // manifest has no layout to guess from
    CHECK(validate_contract(&missing_semantics, &error) == EF_INVALID_ARGUMENT);
    return 0;
}

int test_four_validation_layers() {
    ef_contract_error_t error;
    ef_contract_t c = two_port_contract();
    CHECK(validate_contract(&c, &error) == EF_OK);

    // Layer 3: runtime capability provenance (supported vs unknown vs invalid).
    ef_runtime_capabilities_t caps = make_caps(2, 2, "fp32", true);
    CHECK(validate_contract_runtime(&c, &caps, &error) == EF_OK);
    ef_runtime_capabilities_t no_dtype = make_caps(0, 2, "fp32", true);
    CHECK(validate_contract_runtime(&c, &no_dtype, &error) == EF_NOT_SUPPORTED);
    CHECK(error.layer == EF_CONTRACT_LAYER_RUNTIME_COMPAT &&
          error.code == EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY);
    ef_contract_t int_contract = c;
    int_contract.inputs[0].dtype = EF_DTYPE_INT32;
    int_contract.inputs[0].has_bounds = 0;
    int_contract.inputs[0].flags = 0;
    int_contract.outputs[0].dtype = EF_DTYPE_INT32;
    int_contract.outputs[0].flags = 0;
    CHECK(validate_contract(&int_contract, &error) == EF_OK);
    CHECK(validate_contract_runtime(&int_contract, &caps, &error) == EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_DTYPE);
    ef_runtime_capabilities_t no_precision = make_caps(2, 0, "", true);
    CHECK(validate_contract_runtime(&c, &no_precision, &error) == EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_RUNTIME_UNKNOWN_CAPABILITY);
    ef_runtime_capabilities_t wrong_precision = make_caps(2, 1, "int8", true);
    CHECK(validate_contract_runtime(&c, &wrong_precision, &error) == EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_RUNTIME_UNSUPPORTED_PRECISION);
    ef_runtime_capabilities_t unfinalized = make_caps(2, 2, "fp32", false);
    CHECK(validate_contract_runtime(&c, &unfinalized, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.code == EF_CONTRACT_ERR_RUNTIME_SNAPSHOT_INVALID);

    // Layer 4: instance values (layout exact, no implicit NHWC->NCHW).
    const uint32_t shape[4] = {1, 3, 2, 2};
    const size_t bytes = 12 * sizeof(float);
    std::vector<float> data(12);
    for (int i = 0; i < 12; ++i) data[i] = static_cast<float>(i) / 12.0f; // in [-1,1]
    ef_tensor_desc_t desc{};
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    desc.dtype = EF_DTYPE_FLOAT32;
    desc.rank = 4;
    for (int i = 0; i < 4; ++i) desc.shape[i] = shape[i];
    desc.data = data.data();
    desc.data_size = bytes;
    ef_contract_bound_value_t binding{};
    binding.struct_size = sizeof binding;
    binding.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
    std::snprintf(binding.port_name, sizeof binding.port_name, "%s", "image");
    binding.present = 1;
    binding.layout = EF_CONTRACT_LAYOUT_NCHW;
    binding.tensor = &desc;
    CHECK(validate_contract_values(&c, &binding, 1, false, &error) == EF_OK);

    ef_contract_bound_value_t wrong_layout = binding;
    wrong_layout.layout = EF_CONTRACT_LAYOUT_NHWC; // worked example: rejected
    CHECK(validate_contract_values(&c, &wrong_layout, 1, false, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.layer == EF_CONTRACT_LAYER_STATIC_TYPES &&
          error.code == EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH && error.port_index == 0);

    ef_tensor_desc_t bad_desc = desc;
    ef_contract_bound_value_t bad = binding;
    bad_desc.dtype = EF_DTYPE_INT32;
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_DTYPE_MISMATCH);
    bad = binding;
    bad_desc = desc;
    bad_desc.rank = 3;
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_RANK_MISMATCH);
    bad = binding;
    bad_desc = desc;
    bad_desc.shape[2] = 3;
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_SHAPE_MISMATCH);
    bad = binding;
    bad_desc = desc;
    bad_desc.data_size = bytes - 4;
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_BYTE_LENGTH);
    bad = binding;
    bad_desc = desc;
    bad_desc.data = nullptr;
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_TENSOR_INVALID);
    bad = binding;
    bad_desc = desc;
    bad_desc.shape[0] = 0;
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_SHAPE_MISMATCH);
    bad = binding;
    bad.present = 0; // missing required input
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_MISSING);
    std::vector<float> nan_data = data;
    nan_data[5] = std::numeric_limits<float>::quiet_NaN();
    bad = binding;
    bad_desc = desc;
    bad_desc.data = nan_data.data();
    bad.tensor = &bad_desc;
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_NON_FINITE);
    std::vector<float> inf_data = data;
    inf_data[2] = std::numeric_limits<float>::infinity();
    bad_desc.data = inf_data.data();
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_NON_FINITE);
    std::vector<float> oob = data;
    oob[3] = 2.5f;
    bad_desc.data = oob.data();
    CHECK(validate_contract_values(&c, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_OUT_OF_BOUNDS);
    CHECK(std::strstr(error.message, "2.5") == nullptr); // no raw values echoed
    CHECK(std::strstr(error.message, "nan") == nullptr);

    // Dynamic bounds enforced at instance time.
    ef_contract_t dynamic = c;
    dynamic.inputs[0].shape_min[2] = 1;
    dynamic.inputs[0].shape_min[3] = 1;
    dynamic.inputs[0].shape_max[2] = 2;
    dynamic.inputs[0].shape_max[3] = 2;
    desc.shape[2] = 3;
    bad = binding;
    bad.tensor = &desc;
    CHECK(validate_contract_values(&dynamic, &bad, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_DYNAMIC_OUT_OF_BOUNDS);
    desc.shape[2] = 2;

    // Optional port may be absent.
    ef_contract_t optional = c;
    optional.inputs[0].optionality = EF_CONTRACT_OPTIONALITY_OPTIONAL;
    CHECK(validate_contract(&optional, &error) == EF_OK);
    ef_contract_bound_value_t absent = binding;
    absent.present = 0;
    CHECK(validate_contract_values(&optional, &absent, 1, false, &error) == EF_OK);
    CHECK(validate_contract_values(&optional, nullptr, 0, false, &error) == EF_OK);

    // Duplicate/unknown binding, malformed binding, privacy-safe unknown name.
    ef_contract_bound_value_t two[2] = {binding, binding};
    CHECK(validate_contract_values(&c, two, 2, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_DUPLICATE_PORT);
    ef_contract_bound_value_t unknown = binding;
    std::snprintf(unknown.port_name, sizeof unknown.port_name, "%s", "other");
    CHECK(validate_contract_values(&c, &unknown, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_UNKNOWN_PORT && error.port_name[0] == '\0');
    ef_contract_bound_value_t malformed = binding;
    malformed.struct_version = 99;
    CHECK(validate_contract_values(&c, &malformed, 1, false, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_STRUCT);

    // Deterministic multi-error order: contract port order / first error.
    ef_contract_t multi = c;
    const int64_t odims[2] = {1, 2};
    multi.input_count = 2;
    multi.inputs[1] = tensor("second", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
                             EF_CONTRACT_OPTIONALITY_REQUIRED,
                             EF_CONTRACT_NORMALIZATION_NONE, EF_CONTRACT_SEMANTIC_GENERIC, 2,
                             odims, odims, EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE);
    multi.inputs[1].shape_min[0] = 1;
    multi.inputs[1].shape_max[0] = 1;
    multi.inputs[1].shape_min[1] = 2;
    multi.inputs[1].shape_max[1] = 2;
    // second declaration uses valid rank2; first value has wrong layout, second wrong dtype.
    ef_tensor_desc_t second_desc = desc;
    second_desc.dtype = EF_DTYPE_INT32;
    ef_contract_bound_value_t bindings[2];
    bindings[0] = binding;
    bindings[0].layout = EF_CONTRACT_LAYOUT_NHWC;
    bindings[1] = binding;
    std::snprintf(bindings[1].port_name, sizeof bindings[1].port_name, "%s", "second");
    bindings[1].tensor = &second_desc;
    CHECK(validate_contract_values(&multi, bindings, 2, false, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.port_index == 0 && error.code == EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH);

    // Output layer: missing/mismatch rejected; valid output passes.
    ef_contract_bound_value_t out_binding{};
    out_binding.struct_size = sizeof out_binding;
    out_binding.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
    std::snprintf(out_binding.port_name, sizeof out_binding.port_name, "%s", "embedding");
    out_binding.present = 1;
    out_binding.layout = EF_CONTRACT_LAYOUT_FLAT;
    const int64_t outdims[2] = {1, 2};
    std::vector<float> outdata = {1.0f, -1.0f};
    ef_tensor_desc_t out_desc{};
    out_desc.struct_size = sizeof out_desc;
    out_desc.struct_version = EF_TENSOR_DESC_VERSION;
    out_desc.dtype = EF_DTYPE_FLOAT32;
    out_desc.rank = 2;
    out_desc.shape[0] = outdims[0];
    out_desc.shape[1] = outdims[1];
    out_desc.data = outdata.data();
    out_desc.data_size = outdata.size() * sizeof(float);
    out_binding.tensor = &out_desc;
    CHECK(validate_contract_values(&c, &out_binding, 1, true, &error) == EF_OK);
    ef_contract_bound_value_t missing_out = out_binding;
    missing_out.present = 0;
    CHECK(validate_contract_values(&c, &missing_out, 1, true, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_OUTPUT_MISSING);
    ef_contract_bound_value_t bad_out = out_binding;
    bad_out.layout = EF_CONTRACT_LAYOUT_NCHW;
    CHECK(validate_contract_values(&c, &bad_out, 1, true, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH);
    return 0;
}

int test_operations_conversion_and_custom_policy() {
    ef_operation_info_t infos[8];
    uint32_t count = 0;
    CHECK(list_operations(infos, 8, &count) == EF_OK);
    CHECK(count == 1);
    CHECK(std::string(infos[0].operation_id) == "layout_nhwc_to_nchw_normalize");
    CHECK(infos[0].operation_version == 1 && infos[0].declared_copies == 1 &&
          infos[0].declared_allocations == 1 && (infos[0].flags & 1u) != 0);
    ef_contract_error_t error;
    ef_operation_desc_t desc{};
    CHECK(describe_operation("layout_nhwc_to_nchw_normalize", 1, &desc, &error) == EF_OK);
    CHECK(desc.input_contract.input_count == 1 && desc.output_contract.output_count == 1);
    CHECK(desc.input_contract.inputs[0].layout == EF_CONTRACT_LAYOUT_NHWC &&
          desc.input_contract.inputs[0].dtype == EF_DTYPE_UINT8);
    CHECK(desc.output_contract.outputs[0].layout == EF_CONTRACT_LAYOUT_NCHW &&
          desc.output_contract.outputs[0].normalization ==
              EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1);
    CHECK(desc.declared_copies == 1 && desc.max_resource_estimate_bytes > 0);
    CHECK(describe_operation("missing.op", 1, &desc, &error) == EF_NOT_FOUND &&
          error.code == EF_CONTRACT_ERR_OPERATION_UNKNOWN);
    CHECK(describe_operation("layout_nhwc_to_nchw_normalize", 2, &desc, &error) == EF_NOT_FOUND &&
          error.code == EF_CONTRACT_ERR_OPERATION_VERSION);

    // Golden conversion NHWC U8 [1,2,2,3] -> NCHW F32 normalized 0..1.
    uint8_t pixels[12] = {0, 51, 102, 153, 204, 255, 10, 20, 30, 40, 50, 60};
    ef_tensor_desc_t in_desc{};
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
    ef_contract_bound_value_t input{};
    input.struct_size = sizeof input;
    input.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
    std::snprintf(input.port_name, sizeof input.port_name, "%s", "image");
    input.present = 1;
    input.layout = EF_CONTRACT_LAYOUT_NHWC;
    input.tensor = &in_desc;
    const int64_t mn[4] = {1, 3, 2, 2};
    const int64_t mx[4] = {1, 3, 2, 2};
    ef_contract_t required = contract_one(
        "model.input.required", false,
        tensor("image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
               EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_UNIT_RANGE_0_1,
               EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, mn, mx,
               EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE, 1, 0.0, 1.0));
    OperationOutput output;
    CHECK(execute_operation("layout_nhwc_to_nchw_normalize", 1, &input, 1, &required, &output,
                            &error) == EF_OK);
    CHECK(output.buffer != nullptr && output.meta.copies == 1);
    CHECK(output.meta.dtype == EF_DTYPE_FLOAT32 && output.meta.rank == 4 &&
          output.meta.layout == EF_CONTRACT_LAYOUT_NCHW);
    CHECK(output.meta.byte_length == 12 * sizeof(float) &&
          output.meta.bytes_allocated == output.meta.byte_length &&
          output.meta.estimated_bytes == output.meta.byte_length);
    const float* converted = reinterpret_cast<const float*>(output.buffer->data());
    CHECK(std::fabs(converted[0] - 0.0f) < 1e-6f);
    // NCHW index ch*hw + y*w + x; NHWC source index (y*w+x)*3+ch.
    CHECK(std::fabs(converted[2] - (10.0f / 255.0f)) < 1e-6f);
    CHECK(std::fabs(converted[6] - (20.0f / 255.0f)) < 1e-6f);
    CHECK(std::fabs(converted[9] - 1.0f) < 1e-6f);
    CHECK(std::fabs(converted[11] - (60.0f / 255.0f)) < 1e-6f);
    for (float v : std::vector<float>(converted, converted + 12)) {
        CHECK(std::isfinite(v) && v >= 0.0f && v <= 1.0f);
    }

    // Output revalidation against downstream contract fails with OPERATION_OUTPUT_MISMATCH.
    ef_contract_t wrong_downstream = required;
    wrong_downstream.outputs[0].layout = EF_CONTRACT_LAYOUT_NHWC;
    CHECK(execute_operation("layout_nhwc_to_nchw_normalize", 1, &input, 1, &wrong_downstream,
                            &output, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.layer == EF_CONTRACT_LAYER_OPERATION &&
          error.code == EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH && output.buffer == nullptr);
    wrong_downstream = required;
    wrong_downstream.outputs[0].shape_min[2] = 3;
    wrong_downstream.outputs[0].shape_max[2] = 3;
    CHECK(execute_operation("layout_nhwc_to_nchw_normalize", 1, &input, 1, &wrong_downstream,
                            &output, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH && output.buffer == nullptr);
    // Invalid input layout/dtype rejected before conversion; no output allocated.
    ef_contract_bound_value_t bad_input = input;
    bad_input.layout = EF_CONTRACT_LAYOUT_NCHW;
    CHECK(execute_operation("layout_nhwc_to_nchw_normalize", 1, &bad_input, 1, &required,
                            &output, &error) == EF_INVALID_ARGUMENT);
    CHECK(error.layer == EF_CONTRACT_LAYER_STATIC_TYPES &&
          error.code == EF_CONTRACT_ERR_VALUE_LAYOUT_MISMATCH && output.buffer == nullptr);
    ef_tensor_desc_t bad_desc = in_desc;
    bad_desc.dtype = EF_DTYPE_FLOAT32;
    bad_input = input;
    bad_input.tensor = &bad_desc;
    CHECK(execute_operation("layout_nhwc_to_nchw_normalize", 1, &bad_input, 1, &required,
                            &output, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_VALUE_DTYPE_MISMATCH && output.buffer == nullptr);

    // Custom operation registration policy: schema verified, unapproved not selectable.
    const int64_t cmn[2] = {1, 12};
    const int64_t cmx[2] = {1, 12};
    ef_contract_t ci = contract_one(
        "test.input", true,
        tensor("x", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_FLAT,
               EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
               EF_CONTRACT_SEMANTIC_GENERIC, 2, cmn, cmx,
               EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE));
    ef_contract_t co = contract_one(
        "test.output", false,
        tensor("y", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_FLAT,
               EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
               EF_CONTRACT_SEMANTIC_GENERIC, 2, cmn, cmx,
               EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE));
    std::vector<float> custom_values(12, 0.5f);
    ef_tensor_desc_t custom_desc{};
    custom_desc.struct_size = sizeof custom_desc;
    custom_desc.struct_version = EF_TENSOR_DESC_VERSION;
    custom_desc.dtype = EF_DTYPE_FLOAT32;
    custom_desc.rank = 2;
    custom_desc.shape[0] = 1;
    custom_desc.shape[1] = 12;
    custom_desc.data = custom_values.data();
    custom_desc.data_size = custom_values.size() * sizeof(float);
    ef_contract_bound_value_t custom_input{};
    custom_input.struct_size = sizeof custom_input;
    custom_input.struct_version = EF_CONTRACT_BOUND_VALUE_VERSION;
    std::snprintf(custom_input.port_name, sizeof custom_input.port_name, "%s", "x");
    custom_input.present = 1;
    custom_input.layout = EF_CONTRACT_LAYOUT_FLAT;
    custom_input.tensor = &custom_desc;
    std::string reg_error;
    CustomOperationInput custom;
    custom.operation_id = "test.unapproved";
    custom.operation_version = 1;
    custom.input_contract = ci;
    custom.output_contract = co;
    custom.declared_copies = 0;
    custom.declared_allocations = 1;
    custom.max_resource_estimate_bytes = 1024;
    custom.allowlisted = false;
    custom.impl = [](const std::vector<const ef_contract_bound_value_t*>&,
                     std::vector<uint8_t>* out, OperationOutputMeta* meta,
                     std::string*) -> ef_status_t {
        out->assign(48, 0);
        std::memset(meta, 0, sizeof *meta);
        meta->dtype = EF_DTYPE_FLOAT32;
        meta->rank = 2;
        meta->dims[0] = 1;
        meta->dims[1] = 12;
        meta->layout = EF_CONTRACT_LAYOUT_FLAT;
        meta->byte_length = out->size();
        meta->bytes_allocated = out->size();
        meta->copies = 0;
        return EF_OK;
    };
    CHECK(register_custom_operation(custom, &reg_error) == EF_OK);
    ef_operation_desc_t unapproved_desc{};
    CHECK(describe_operation("test.unapproved", 1, &unapproved_desc, &error) == EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_OPERATION_UNAVAILABLE);
    CHECK(execute_operation("test.unapproved", 1, &custom_input, 1, nullptr, &output, &error) ==
          EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_OPERATION_UNAVAILABLE);
    CustomOperationInput invalid = custom;
    invalid.operation_id = "test.badcontract";
    invalid.input_contract.inputs[0].dtype = static_cast<ef_dtype_t>(99);
    CHECK(register_custom_operation(invalid, &reg_error) == EF_INVALID_ARGUMENT);
    invalid = custom;
    invalid.operation_id = "test.badsig";
    invalid.input_contract = co; // output side on input contract
    CHECK(register_custom_operation(invalid, &reg_error) == EF_INVALID_ARGUMENT);
    invalid = custom;
    invalid.operation_id = "test.badresource";
    invalid.max_resource_estimate_bytes = 0;
    CHECK(register_custom_operation(invalid, &reg_error) == EF_INVALID_ARGUMENT);
    invalid = custom;
    invalid.operation_id = "test.badalloc";
    invalid.declared_allocations = 0;
    CHECK(register_custom_operation(invalid, &reg_error) == EF_INVALID_ARGUMENT);
    invalid = custom;
    invalid.operation_id = "prod.notallowed";
    CHECK(register_custom_operation(invalid, &reg_error) == EF_NOT_SUPPORTED);
    invalid = custom;
    invalid.operation_id = "test.unapproved";
    CHECK(register_custom_operation(invalid, &reg_error) == EF_CONFLICT);

    // Approved custom op path (internal test seam): failure cleanup, bad output, resource lie.
    custom.operation_id = "test.fail";
    custom.allowlisted = true;
    custom.impl = [](const std::vector<const ef_contract_bound_value_t*>&,
                     std::vector<uint8_t>*, OperationOutputMeta*, std::string* err) {
        if (err) *err = "custom operation failed";
        return EF_RUNTIME_ERROR;
    };
    CHECK(register_custom_operation(custom, &reg_error) == EF_OK);
    CHECK(execute_operation("test.fail", 1, &custom_input, 1, nullptr, &output, &error) ==
          EF_RUNTIME_ERROR);
    CHECK(error.code == EF_CONTRACT_ERR_OPERATION_FAILED && output.buffer == nullptr);
    custom.operation_id = "test.bad_output";
    custom.impl = [](const std::vector<const ef_contract_bound_value_t*>&,
                     std::vector<uint8_t>* out, OperationOutputMeta* meta,
                     std::string*) -> ef_status_t {
        out->assign(4, 0);
        std::memset(meta, 0, sizeof *meta);
        meta->dtype = EF_DTYPE_INT32; // wrong output dtype vs contract
        meta->rank = 2;
        meta->dims[0] = 1;
        meta->dims[1] = 1;
        meta->layout = EF_CONTRACT_LAYOUT_FLAT;
        meta->byte_length = 4;
        meta->bytes_allocated = 4;
        meta->copies = 0;
        return EF_OK;
    };
    CHECK(register_custom_operation(custom, &reg_error) == EF_OK);
    CHECK(execute_operation("test.bad_output", 1, &custom_input, 1, nullptr, &output, &error) ==
          EF_INVALID_ARGUMENT);
    CHECK(error.layer == EF_CONTRACT_LAYER_OPERATION &&
          error.code == EF_CONTRACT_ERR_OPERATION_OUTPUT_MISMATCH && output.buffer == nullptr);
    custom.operation_id = "test.resource_lie";
    custom.max_resource_estimate_bytes = 16;
    custom.impl = [](const std::vector<const ef_contract_bound_value_t*>&,
                     std::vector<uint8_t>* out, OperationOutputMeta* meta,
                     std::string*) -> ef_status_t {
        out->assign(32, 0);
        std::memset(meta, 0, sizeof *meta);
        meta->dtype = EF_DTYPE_FLOAT32;
        meta->rank = 2;
        meta->dims[0] = 1;
        meta->dims[1] = 8;
        meta->layout = EF_CONTRACT_LAYOUT_FLAT;
        meta->byte_length = 32;
        meta->bytes_allocated = 32;
        meta->copies = 0;
        return EF_OK;
    };
    CHECK(register_custom_operation(custom, &reg_error) == EF_OK);
    CHECK(execute_operation("test.resource_lie", 1, &custom_input, 1, nullptr, &output, &error) ==
          EF_QUOTA);
    CHECK(error.code == EF_CONTRACT_ERR_OPERATION_RESOURCE && output.buffer == nullptr);
    custom.operation_id = "test.good";
    custom.max_resource_estimate_bytes = 1024;
    custom.impl = [](const std::vector<const ef_contract_bound_value_t*>&,
                     std::vector<uint8_t>* out, OperationOutputMeta* meta,
                     std::string*) -> ef_status_t {
        out->assign(48, 0);
        std::memset(meta, 0, sizeof *meta);
        meta->dtype = EF_DTYPE_FLOAT32;
        meta->rank = 2;
        meta->dims[0] = 1;
        meta->dims[1] = 12;
        meta->layout = EF_CONTRACT_LAYOUT_FLAT;
        meta->byte_length = 48;
        meta->bytes_allocated = 48;
        meta->copies = 0;
        return EF_OK;
    };
    CHECK(register_custom_operation(custom, &reg_error) == EF_OK);
    CHECK(execute_operation("test.good", 1, &custom_input, 1, nullptr, &output, &error) == EF_OK);
    CHECK(output.buffer != nullptr && output.meta.byte_length == 48);
    clear_custom_operations_for_test();
    CHECK(describe_operation("test.good", 1, &desc, &error) == EF_NOT_FOUND);
    return 0;
}

int test_predictor_spec_roundtrip_and_registry() {
    ef_contract_error_t error;
    ef_contract_t c = two_port_contract();
    // Predictor spec: caller input == model input (F32 NCHW [1,3,2,2]); model output == caller output.
    const int64_t mn[4] = {1, 3, 2, 2};
    const int64_t mx[4] = {1, 3, 2, 2};
    ef_contract_t input_contract = contract_one(
        "spec.input", true,
        tensor("image", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_NCHW,
               EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_UNIT_RANGE_MINUS1_1,
               EF_CONTRACT_SEMANTIC_IMAGE_RGB, 4, mn, mx, EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE,
               1, -1.0, 1.0));
    const int64_t odn[2] = {1, 2};
    const int64_t odx[2] = {1, 2};
    ef_contract_t output_contract = contract_one(
        "spec.output", false,
        tensor("embedding", EF_DTYPE_FLOAT32, EF_CONTRACT_LAYOUT_FLAT,
               EF_CONTRACT_OPTIONALITY_REQUIRED, EF_CONTRACT_NORMALIZATION_NONE,
               EF_CONTRACT_SEMANTIC_EMBEDDING, 2, odn, odx,
               EF_CONTRACT_TENSOR_FLAG_REQUIRE_FINITE));
    ef_contract_t model_input = input_contract;
    ef_contract_t model_output = output_contract;
    ef_input_provider_info_t provider{};
    provider.struct_size = sizeof provider;
    provider.struct_version = EF_INPUT_PROVIDER_INFO_VERSION;
    std::snprintf(provider.provider_id, sizeof provider.provider_id, "%s", "camera");
    provider.provider_version = 1;
    provider.output_contract = output_contract;
    provider.output_contract.input_count = 0;
    provider.output_contract.output_count = 1;
    provider.output_contract.outputs[0] = input_contract.inputs[0];
    std::snprintf(provider.output_contract.contract_id,
                  sizeof provider.output_contract.contract_id, "%s", "provider.camera");
    ef_contract_t provider_input_equiv = input_contract; // output side bundle
    provider_input_equiv.input_count = 0;
    provider_input_equiv.output_count = 1;
    provider_input_equiv.outputs[0] = input_contract.inputs[0];
    provider.output_contract = provider_input_equiv;
    CHECK(validate_provider(provider, &error) == EF_OK);

    ef_predictor_spec_t spec{};
    spec.struct_size = sizeof spec;
    spec.struct_version = EF_PREDICTOR_SPEC_VERSION;
    std::snprintf(spec.predictor_id, sizeof spec.predictor_id, "%s", "face-mesh-live");
    spec.predictor_version = 1;
    std::snprintf(spec.model_id, sizeof spec.model_id, "%s", "tinycnn");
    spec.model_version = 1;
    std::snprintf(spec.variant, sizeof spec.variant, "%s", "fp32");
    for (int i = 0; i < EF_MODEL_DIGEST_HEX; ++i) spec.manifest_digest[i] = 'a';
    spec.manifest_digest[EF_MODEL_DIGEST_HEX] = '\0';
    spec.input_contract = input_contract;
    spec.output_contract = output_contract;
    spec.model_input_contract = model_input;
    spec.model_output_contract = model_output;
    std::snprintf(spec.provider_id, sizeof spec.provider_id, "%s", "camera");
    spec.provider_version = 1;
    CHECK(validate_predictor_spec(spec, &error) == EF_OK);

    // Spec canonical serialization/deserialization preserves all fields.
    char text[EF_CONTRACT_MAX_TEXT_BYTES * 2];
    size_t len = 0;
    CHECK(serialize_spec(&spec, text, sizeof text, &len, &error) == EF_OK);
    ef_predictor_spec_t parsed{};
    CHECK(deserialize_spec(text, len, &parsed, &error) == EF_OK);
    CHECK(std::memcmp(&parsed, &spec, sizeof spec) == 0);
    char text2[EF_CONTRACT_MAX_TEXT_BYTES * 2];
    size_t len2 = 0;
    CHECK(serialize_spec(&parsed, text2, sizeof text2, &len2, &error) == EF_OK);
    CHECK(len == len2 && std::memcmp(text, text2, len) == 0);
    const std::string unknown_line = std::string(text) + "mystery=1\n";
    CHECK(deserialize_spec(unknown_line.c_str(), unknown_line.size(), &parsed, &error) ==
          EF_INVALID_ARGUMENT);
    CHECK(error.code == EF_CONTRACT_ERR_UNKNOWN_CRITICAL_FIELD);
    ef_predictor_spec_t bad_spec = spec;
    bad_spec.manifest_digest[0] = 'Z';
    CHECK(validate_predictor_spec(bad_spec, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_PREDICTOR_SPEC_INVALID);
    bad_spec = spec;
    spec.preprocess_count = 1;
    std::snprintf(spec.preprocess_ops[0].operation_id,
                  sizeof spec.preprocess_ops[0].operation_id, "%s",
                  "layout_nhwc_to_nchw_normalize");
    spec.preprocess_ops[0].operation_version = 1;
    // model input contract F32 NCHW; op output matches semantically? op uses dynamic bounds,
    // chain compatibility tested in conformance with model contracts.
    CHECK(serialize_spec(&spec, text, sizeof text, &len, &error) == EF_OK);
    CHECK(deserialize_spec(text, len, &parsed, &error) == EF_OK);
    CHECK(parsed.preprocess_count == 1 &&
          std::string(parsed.preprocess_ops[0].operation_id) == "layout_nhwc_to_nchw_normalize");
    spec.preprocess_count = 0;

    // Registry lifecycle: duplicate immutable specs/provider conflict, sorted lookup/list.
    PredictorRegistry registry;
    CHECK(registry.register_provider(provider, &error) == EF_OK);
    CHECK(registry.register_provider(provider, &error) == EF_CONFLICT);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_PROVIDER_DUPLICATE);
    CHECK(registry.register_spec(spec, &error) == EF_OK);
    CHECK(registry.register_spec(spec, &error) == EF_CONFLICT);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_DUPLICATE);
    ef_predictor_spec_t spec_b = spec;
    std::snprintf(spec_b.predictor_id, sizeof spec_b.predictor_id, "%s", "alpha");
    spec_b.predictor_version = 2;
    CHECK(registry.register_spec(spec_b, &error) == EF_OK);
    const auto listed = registry.list();
    CHECK(listed.size() == 2 && std::string(listed[0].predictor_id) == "alpha" &&
          listed[1].predictor_version == 1);
    ef_predictor_spec_t looked{};
    CHECK(registry.lookup("face-mesh-live", 1, &looked, &error) == EF_OK);
    CHECK(std::memcmp(&looked, &spec, sizeof spec) == 0);
    CHECK(registry.lookup("face-mesh-live", 2, &looked, &error) == EF_NOT_FOUND &&
          error.code == EF_CONTRACT_ERR_PREDICTOR_MISSING);

    // Precheck failure ordering: missing provider / untrusted / trust digest mismatch /
    // unknown capability before any model lookup.
    PredictorRegistry empty_registry;
    CHECK(empty_registry.register_spec(spec, &error) == EF_OK);
    ef_input_provider_info_t dummy_provider = provider;
    ef_trust_verdict_report_t trust{};
    trust.struct_size = sizeof trust;
    trust.struct_version = EF_TRUST_VERDICT_VERSION;
    trust.verdict = EF_TRUST_VERDICT_TRUSTED;
    std::snprintf(trust.manifest_digest, sizeof trust.manifest_digest, "%s", spec.manifest_digest);
    std::memset(trust.metadata_digest, 'b', EF_MODEL_DIGEST_HEX);
    trust.metadata_digest[EF_MODEL_DIGEST_HEX] = '\0';
    std::snprintf(trust.key_id, sizeof trust.key_id, "%s", "key-a");
    ResolutionPrecheck pre;
    ef_runtime_capabilities_t caps = make_caps(2, 2, "fp32", true);
    CHECK(precheck_resolution(empty_registry, "face-mesh-live", 1, nullptr, &caps, &trust, &pre,
                              &error) == EF_NOT_FOUND);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_PROVIDER_MISSING);
    PredictorRegistry with_provider;
    CHECK(with_provider.register_provider(provider, &error) == EF_OK);
    CHECK(with_provider.register_spec(spec, &error) == EF_OK);
    ef_trust_verdict_report_t untrusted = trust;
    untrusted.verdict = EF_TRUST_VERDICT_UNTRUSTED;
    CHECK(precheck_resolution(with_provider, "face-mesh-live", 1, nullptr, &caps, &untrusted, &pre,
                              &error) == EF_UNTRUSTED);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_TRUST_UNVERIFIED);
    ef_trust_verdict_report_t mismatch = trust;
    mismatch.manifest_digest[0] = 'f';
    CHECK(precheck_resolution(with_provider, "face-mesh-live", 1, nullptr, &caps, &mismatch, &pre,
                              &error) == EF_UNTRUSTED);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_TRUST_MISMATCH);
    ef_runtime_capabilities_t unknown_caps = make_caps(0, 2, "fp32", true);
    CHECK(precheck_resolution(with_provider, "face-mesh-live", 1, nullptr, &unknown_caps, &trust,
                              &pre, &error) == EF_NOT_SUPPORTED);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN);
    CHECK(precheck_resolution(with_provider, "face-mesh-live", 1, nullptr, nullptr, &trust, &pre,
                              &error) == EF_INVALID_ARGUMENT);
    CHECK(error.code == EF_CONTRACT_ERR_PREDICTOR_RUNTIME_UNKNOWN);

    // Resolution digest determinism and tamper detection.
    ef_predictor_resolution_t resolution{};
    resolution.struct_size = sizeof resolution;
    resolution.struct_version = EF_PREDICTOR_RESOLUTION_VERSION;
    std::snprintf(resolution.predictor_id, sizeof resolution.predictor_id, "%s", "p");
    resolution.predictor_version = 1;
    std::snprintf(resolution.model_id, sizeof resolution.model_id, "%s", "tinycnn");
    resolution.model_version = 1;
    std::snprintf(resolution.variant, sizeof resolution.variant, "%s", "fp32");
    std::memset(resolution.manifest_digest, 'a', EF_MODEL_DIGEST_HEX);
    resolution.manifest_digest[EF_MODEL_DIGEST_HEX] = '\0';
    std::memset(resolution.artifact_sha256, 'b', EF_MODEL_DIGEST_HEX);
    resolution.artifact_sha256[EF_MODEL_DIGEST_HEX] = '\0';
    resolution.artifact_bytes = 100;
    resolution.model_state = EF_MODEL_STATE_INSTALLED;
    resolution.model_verdict = EF_MODEL_VERDICT_COMPATIBLE;
    resolution.runtime_resolution.struct_size = sizeof resolution.runtime_resolution;
    resolution.runtime_resolution.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    std::snprintf(resolution.runtime_resolution.model_id,
                  sizeof resolution.runtime_resolution.model_id, "%s", "tinycnn");
    resolution.runtime_resolution.version = 1;
    std::snprintf(resolution.runtime_resolution.variant,
                  sizeof resolution.runtime_resolution.variant, "%s", "fp32");
    std::snprintf(resolution.runtime_resolution.manifest_digest,
                  sizeof resolution.runtime_resolution.manifest_digest, "%s",
                  resolution.manifest_digest);
    std::snprintf(resolution.runtime_resolution.artifact_sha256,
                  sizeof resolution.runtime_resolution.artifact_sha256, "%s",
                  resolution.artifact_sha256);
    resolution.runtime_resolution.artifact_bytes = 100;
    std::snprintf(resolution.runtime_resolution.runtime_id,
                  sizeof resolution.runtime_resolution.runtime_id, "%s", "test-runtime");
    std::snprintf(resolution.runtime_resolution.runtime_version,
                  sizeof resolution.runtime_resolution.runtime_version, "%s", "1.5.0");
    std::snprintf(resolution.runtime_resolution.build_id,
                  sizeof resolution.runtime_resolution.build_id, "%s", "b");
    std::snprintf(resolution.runtime_resolution.snapshot_key,
                  sizeof resolution.runtime_resolution.snapshot_key, "%s", caps.snapshot_key);
    resolution.runtime_resolution.state = EF_MODEL_STATE_INSTALLED;
    resolution.runtime_resolution.verdict = EF_MODEL_VERDICT_COMPATIBLE;
    resolution.trusted = 1;
    std::snprintf(resolution.trust_metadata_digest, sizeof resolution.trust_metadata_digest,
                  "%s", trust.metadata_digest);
    std::snprintf(resolution.trust_key_id, sizeof resolution.trust_key_id, "%s", "key-a");
    std::snprintf(resolution.provider_id, sizeof resolution.provider_id, "%s", "camera");
    resolution.provider_version = 1;
    for (char* digest_field : {resolution.input_contract_digest, resolution.output_contract_digest,
                               resolution.model_input_contract_digest,
                               resolution.model_output_contract_digest}) {
        std::memset(digest_field, 'c', EF_CONTRACT_DIGEST_HEX);
        digest_field[EF_CONTRACT_DIGEST_HEX] = '\0';
    }
    const std::string rd = resolution_digest_hex(resolution);
    std::snprintf(resolution.resolution_digest, sizeof resolution.resolution_digest, "%s",
                  rd.c_str());
    CHECK(validate_resolution_report(resolution, &error) == EF_OK);
    ef_predictor_resolution_t tampered = resolution;
    tampered.runtime_resolution.snapshot_key[0] =
        tampered.runtime_resolution.snapshot_key[0] == 'a' ? 'b' : 'a';
    CHECK(validate_resolution_report(tampered, &error) == EF_INVALID_ARGUMENT &&
          error.code == EF_CONTRACT_ERR_PREDICTOR_RESOLUTION_INVALID);
    tampered = resolution;
    tampered.trusted = 0;
    CHECK(validate_resolution_report(tampered, &error) == EF_INVALID_ARGUMENT);
    return 0;
}

}  // namespace

int main() {
    if (test_schema_roundtrip_and_privacy() != 0) return 1;
    if (test_four_validation_layers() != 0) return 1;
    if (test_operations_conversion_and_custom_policy() != 0) return 1;
    if (test_predictor_spec_roundtrip_and_registry() != 0) return 1;
    std::printf("M8 contract unit OK\n");
    return 0;
}
