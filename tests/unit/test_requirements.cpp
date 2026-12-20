// W4-A03 — model requirement extraction tests (ADR-0008 D1–D3).
//
// Verified metadata only: format, tensor contract, optional identity/version/
// operator/feature claims. Synthetic records; no ExecuTorch, no model files.
#include "compat/requirements.h"
#include "tensor/dtype.h"

#include <cstdint>
#include <iostream>
#include <initializer_list>
#include <stdexcept>
#include <string>

namespace {

using namespace edgeflow::compat;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_ok(const RequirementExtraction& result, const char* what) {
    if (!result.ok) throw std::runtime_error(std::string(what) + ": extraction failed: " + result.error);
    if (!result.error.empty()) throw std::runtime_error(std::string(what) + ": error set on success");
}

void expect_error(const RequirementExtraction& result, const std::string& prefix, const char* what) {
    if (result.ok) throw std::runtime_error(std::string(what) + ": expected failure but extraction succeeded");
    if (result.error.rfind(prefix, 0) != 0) {
        throw std::runtime_error(std::string(what) + ": expected error starting \"" + prefix +
                                 "\", got \"" + result.error + "\"");
    }
}

edgeflow::TensorSpec make_spec(ef_dtype_t dtype, std::initializer_list<std::int64_t> dims) {
    edgeflow::TensorSpec spec;
    spec.dtype = dtype;
    spec.rank = static_cast<std::uint32_t>(dims.size());
    std::size_t count = 1;
    std::uint32_t index = 0;
    for (const std::int64_t dim : dims) {
        spec.shape[index++] = dim;
        if (dim > 0) count *= static_cast<std::size_t>(dim);
    }
    spec.element_count = count;
    spec.byte_count = count * edgeflow::dtype_size(dtype);
    return spec;
}

ModelDescriptor tinycnn_descriptor() {
    ModelDescriptor descriptor;
    descriptor.model_identity = "tinycnn@b1b35f77";
    descriptor.verified_identity = "tinycnn@b1b35f77";
    descriptor.format = "pte";
    descriptor.input_spec = make_spec(EF_DTYPE_FLOAT32, {1, 3, 32, 32});
    descriptor.output_spec = make_spec(EF_DTYPE_FLOAT32, {1, 10});
    return descriptor;
}

void test_valid_extraction() {
    const ModelDescriptor descriptor = tinycnn_descriptor();
    const RequirementExtraction result = extract_model_requirements(descriptor);
    expect_ok(result, "valid descriptor");

    const ModelRequirements& requirements = result.requirements;
    check(requirements.model_identity == "tinycnn@b1b35f77", "identity not preserved");
    check(requirements.format == "pte", "format not copied");
    check(requirements.min_runtime_version.empty(), "min_runtime_version must stay empty");
    check(requirements.required_operators.empty(), "operator list must stay empty");
    check(requirements.operators_known.state == EvidenceState::Unknown,
          "operators_known must be Unknown without a declared inventory");
    check(requirements.operators_known.source == "no approved operator extraction exists",
          "operators_known source");
    check(edgeflow::tensor_specs_match(descriptor.input_spec, requirements.input_spec),
          "input spec not copied");
    check(edgeflow::tensor_specs_match(descriptor.output_spec, requirements.output_spec),
          "output spec not copied");
    check(validate_model_requirements(requirements).empty(), "extracted requirements do not validate");
}

void test_identity_rules() {
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.model_identity.clear();
        const RequirementExtraction result = extract_model_requirements(descriptor);
        expect_ok(result, "verified identity only");
        check(result.requirements.model_identity == "tinycnn@b1b35f77",
              "verified identity must be used when manifest identity is absent");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.verified_identity.clear();
        const RequirementExtraction result = extract_model_requirements(descriptor);
        expect_ok(result, "manifest identity only");
        check(result.requirements.model_identity == "tinycnn@b1b35f77",
              "manifest identity must be preserved");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.model_identity.clear();
        descriptor.verified_identity.clear();
        const RequirementExtraction result = extract_model_requirements(descriptor);
        expect_ok(result, "no identity");
        check(result.requirements.model_identity.empty(), "identity must stay empty");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.verified_identity = "tinycnn@different";
        expect_error(extract_model_requirements(descriptor), "model_identity:",
                     "conflicting identities");
    }
}

void test_operator_inventory_rules() {
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.required_operators = {"aten::convolution"};
        expect_error(extract_model_requirements(descriptor), "required_operators:",
                     "operators without declared inventory");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.operator_inventory_declared = true;
        descriptor.required_operators = {"relu", "add", "conv2d", "add"};
        const RequirementExtraction result = extract_model_requirements(descriptor);
        expect_ok(result, "declared operator list");
        check(result.requirements.operators_known.state == EvidenceState::Supported,
              "declared inventory must make operators_known Supported");
        check(result.requirements.required_operators.size() == 3,
              "operator list not normalised");
        check(result.requirements.required_operators[0] == "add" &&
                  result.requirements.required_operators[1] == "conv2d" &&
                  result.requirements.required_operators[2] == "relu",
              "normalised operator order");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.operator_inventory_declared = true;
        const RequirementExtraction result = extract_model_requirements(descriptor);
        expect_ok(result, "declared empty operator list");
        check(result.requirements.operators_known.state == EvidenceState::Supported,
              "declared empty list is a complete claim, not Unknown");
        check(result.requirements.required_operators.empty(), "operator list should be empty");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.operator_inventory_declared = true;
        descriptor.required_operators = {""};
        expect_error(extract_model_requirements(descriptor), "required_operators:",
                     "empty operator entry");
    }
}

void test_device_feature_normalisation() {
    ModelDescriptor descriptor = tinycnn_descriptor();
    descriptor.required_device_features = {"npu", "cpu", "cpu"};
    const RequirementExtraction result = extract_model_requirements(descriptor);
    expect_ok(result, "device feature list");
    check(result.requirements.required_device_features.size() == 2,
          "device features not normalised");
    check(result.requirements.required_device_features[0] == "cpu" &&
              result.requirements.required_device_features[1] == "npu",
          "device feature order");
}

void test_malformed_metadata_fails_closed() {
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.format.clear();
        expect_error(extract_model_requirements(descriptor), "format:", "empty format");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.format = "PTE";
        expect_error(extract_model_requirements(descriptor), "format:", "uppercase format");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.min_runtime_version = "1.2";
        expect_error(extract_model_requirements(descriptor), "min_runtime_version:",
                     "malformed runtime version");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.input_spec.rank = 0;
        expect_error(extract_model_requirements(descriptor), "input_spec:", "bad input rank");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.input_spec.shape[2] = 0;
        expect_error(extract_model_requirements(descriptor), "input_spec:", "zero input dim");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.output_spec.byte_count += 4;
        expect_error(extract_model_requirements(descriptor), "output_spec:", "byte mismatch");
    }
    {
        ModelDescriptor descriptor = tinycnn_descriptor();
        descriptor.output_spec = make_spec(EF_DTYPE_UNKNOWN, {1, 10});
        expect_error(extract_model_requirements(descriptor), "output_spec:", "unknown dtype");
    }
}

void test_metadata_is_copied_not_retained() {
    ModelDescriptor descriptor = tinycnn_descriptor();
    RequirementExtraction result = extract_model_requirements(descriptor);
    expect_ok(result, "copy test");
    descriptor.input_spec.shape[2] = 64;
    descriptor.input_spec.element_count = 1;
    descriptor.input_spec.byte_count = 4;
    check(result.requirements.input_spec.shape[2] == 32 &&
              result.requirements.input_spec.element_count == 3072,
          "requirements were not copied by value");
}

void test_valid_min_version_and_identity_verbatim() {
    ModelDescriptor descriptor = tinycnn_descriptor();
    descriptor.model_identity = "TinyCNN-2026.12/rev A";
    descriptor.verified_identity.clear();
    descriptor.min_runtime_version = "1.2.0";
    const RequirementExtraction result = extract_model_requirements(descriptor);
    expect_ok(result, "identity preserved verbatim");
    check(result.requirements.model_identity == "TinyCNN-2026.12/rev A",
          "identity must be preserved verbatim");
    check(result.requirements.min_runtime_version == "1.2.0", "min version copied");
}

}  // namespace

int main() {
    try {
        test_valid_extraction();
        test_identity_rules();
        test_operator_inventory_rules();
        test_device_feature_normalisation();
        test_malformed_metadata_fails_closed();
        test_metadata_is_copied_not_retained();
        test_valid_min_version_and_identity_verbatim();

        std::cout << "Model requirement extraction test passed: identity, operator inventory, "
                     "normalisation, fail-closed validation, copy semantics\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
