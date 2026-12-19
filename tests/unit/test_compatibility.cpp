// W4-A01 — compatibility data model tests (ADR-0006).
//
// Synthetic records only: no ExecuTorch, no model files, no device probing.
// Every positive case has a negative partner; Unknown must never become support.
#include "compat/compatibility.h"
#include "tensor/dtype.h"

#include <cstdint>
#include <iostream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace edgeflow::compat;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_valid(const std::string& message, const char* what) {
    if (!message.empty()) {
        throw std::runtime_error(std::string(what) + ": unexpected validation error: " + message);
    }
}

void expect_invalid(const std::string& message, const std::string& prefix, const char* what) {
    if (message.empty()) {
        throw std::runtime_error(std::string(what) + ": expected invalid, but validation passed");
    }
    if (message.rfind(prefix, 0) != 0) {
        throw std::runtime_error(std::string(what) + ": expected message starting \"" + prefix +
                                 "\", got \"" + message + "\"");
    }
}

void expect_contains(const std::string& text, const std::string& needle, const char* what) {
    if (text.find(needle) == std::string::npos) {
        throw std::runtime_error(std::string(what) + ": \"" + needle + "\" not found in:\n" + text);
    }
}

edgeflow::TensorSpec make_spec(
    ef_dtype_t dtype,
    std::initializer_list<std::int64_t> dims) {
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

ModelRequirements valid_model() {
    ModelRequirements requirements;
    requirements.model_identity = "tinycnn@b1b35f77";
    requirements.format = "pte";
    requirements.min_runtime_version = "1.2.3";
    requirements.input_spec = make_spec(EF_DTYPE_FLOAT32, {1, 3, 32, 32});
    requirements.output_spec = make_spec(EF_DTYPE_FLOAT32, {1, 10});
    return requirements;
}

RuntimeCapabilities valid_capabilities() {
    RuntimeCapabilities capabilities;
    capabilities.runtime_id = "executorch";
    capabilities.runtime_version = "1.5.0";
    capabilities.report_version = "r1";
    capabilities.source = "ExecuTorchAdapter evidence - release/1.5";
    capabilities.dtypes[EF_DTYPE_FLOAT32] =
        make_evidence(EvidenceState::Supported, "EdgeFlowExecuTorchAdapterTest parity run");
    capabilities.formats["pte"] = make_evidence(EvidenceState::Supported, "adapter allowlist");
    return capabilities;
}

void test_default_evidence() {
    const Evidence evidence;
    check(evidence.state == EvidenceState::Unknown, "default evidence state is not Unknown");
    check(evidence.source == "not reported", "default evidence source is not \"not reported\"");
}

void test_names() {
    check(std::string(evidence_state_name(EvidenceState::Supported)) == "supported", "state name");
    check(std::string(evidence_state_name(EvidenceState::Unsupported)) == "unsupported", "state name");
    check(std::string(evidence_state_name(EvidenceState::Unknown)) == "unknown", "state name");
    check(std::string(compatibility_outcome_name(CompatibilityOutcome::Compatible)) == "compatible",
          "outcome name");
    check(std::string(compatibility_outcome_name(CompatibilityOutcome::Incompatible)) == "incompatible",
          "outcome name");
    check(std::string(compatibility_outcome_name(CompatibilityOutcome::Unknown)) == "unknown",
          "outcome name");
}

void test_merge_table() {
    struct Row {
        EvidenceState a;
        EvidenceState b;
        EvidenceState expected;
    };
    const Row table[] = {
        {EvidenceState::Supported, EvidenceState::Supported, EvidenceState::Supported},
        {EvidenceState::Supported, EvidenceState::Unknown, EvidenceState::Unknown},
        {EvidenceState::Supported, EvidenceState::Unsupported, EvidenceState::Unsupported},
        {EvidenceState::Unknown, EvidenceState::Supported, EvidenceState::Unknown},
        {EvidenceState::Unknown, EvidenceState::Unknown, EvidenceState::Unknown},
        {EvidenceState::Unknown, EvidenceState::Unsupported, EvidenceState::Unsupported},
        {EvidenceState::Unsupported, EvidenceState::Supported, EvidenceState::Unsupported},
        {EvidenceState::Unsupported, EvidenceState::Unknown, EvidenceState::Unsupported},
        {EvidenceState::Unsupported, EvidenceState::Unsupported, EvidenceState::Unsupported},
    };
    for (const Row& row : table) {
        const EvidenceState merged = merge_evidence(row.a, row.b);
        if (merged != row.expected) {
            throw std::runtime_error("merge_evidence mismatch");
        }
    }
    check(merge_evidence(EvidenceState::Supported, EvidenceState::Unknown) == EvidenceState::Unknown,
          "Supported + Unknown must stay Unknown");
    check(merge_evidence(EvidenceState::Unknown, EvidenceState::Unsupported) ==
              EvidenceState::Unsupported,
          "Unknown + Unsupported must be Unsupported");
}

void test_make_evidence() {
    bool threw = false;
    try {
        (void)make_evidence(EvidenceState::Supported, "");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw, "make_evidence(Supported, \"\") must throw");

    const Evidence unknown = make_evidence(EvidenceState::Unknown, "");
    check(unknown.state == EvidenceState::Unknown && unknown.source == "not reported",
          "Unknown evidence did not get the default source");

    const Evidence supported = make_evidence(EvidenceState::Supported, "parity test");
    check(supported.state == EvidenceState::Supported && supported.source == "parity test",
          "make_evidence did not preserve state/source");
}

void test_parse_version() {
    struct Valid {
        const char* text;
        std::uint32_t major;
        std::uint32_t minor;
        std::uint32_t patch;
    };
    const Valid valid[] = {
        {"1.2.3", 1, 2, 3},
        {"0.0.0", 0, 0, 0},
        {"10.20.30", 10, 20, 30},
        {"4294967295.0.1", 4294967295u, 0, 1},
    };
    for (const Valid& entry : valid) {
        RuntimeVersion version;
        if (!parse_runtime_version(entry.text, version)) {
            throw std::runtime_error(std::string("expected valid version: ") + entry.text);
        }
        if (version.major != entry.major || version.minor != entry.minor ||
            version.patch != entry.patch) {
            throw std::runtime_error(std::string("wrong parsed value: ") + entry.text);
        }
    }

    const char* invalid[] = {
        "1.2", "1.2.3.4", "v1.2.3", "1.x.3", "01.2.3", "-1.0.0", "", "1.2.3.",
        ".1.2", "1..2", "4294967296.0.0", "1.2.3 ", " 1.2.3",
    };
    for (const char* text : invalid) {
        RuntimeVersion version{7, 8, 9};
        if (parse_runtime_version(text, version)) {
            throw std::runtime_error(std::string("expected invalid version: ") + text);
        }
        check(version.major == 7 && version.minor == 8 && version.patch == 9,
              "failed parse modified the output");
    }
}

void test_compare_version() {
    const RuntimeVersion low{1, 2, 3};
    const RuntimeVersion low_same{1, 2, 3};
    const RuntimeVersion high_patch{1, 2, 4};
    const RuntimeVersion high_minor{1, 3, 0};
    const RuntimeVersion high_major{2, 0, 0};
    check(compare_runtime_version(low, low_same) == 0, "equal versions");
    check(compare_runtime_version(low, high_patch) == -1, "patch compare");
    check(compare_runtime_version(high_patch, low) == 1, "patch compare reverse");
    check(compare_runtime_version(low, high_minor) == -1, "minor compare");
    check(compare_runtime_version(high_minor, high_major) == -1, "major compare");
}

void test_normalize_names() {
    std::vector<std::string> names{"conv2d", "add", "conv2d", "relu", "add"};
    normalize_names(names);
    check(names.size() == 3, "normalize_names size");
    check(names[0] == "add" && names[1] == "conv2d" && names[2] == "relu",
          "normalize_names order");
}

void test_model_requirements() {
    expect_valid(validate_model_requirements(valid_model()), "valid model");

    {
        ModelRequirements model = valid_model();
        model.min_runtime_version.clear();
        expect_valid(validate_model_requirements(model), "no min version constraint");
    }
    {
        ModelRequirements model = valid_model();
        model.min_runtime_version = "0.0.0";
        expect_valid(validate_model_requirements(model), "zero min version");
    }

    const char* bad_formats[] = {"", "PTE", "p-te", "p te", ".."};
    for (const char* format : bad_formats) {
        ModelRequirements model = valid_model();
        model.format = format;
        expect_invalid(validate_model_requirements(model), "format:", "bad format");
    }

    {
        ModelRequirements model = valid_model();
        model.min_runtime_version = "1.2";
        expect_invalid(validate_model_requirements(model), "min_runtime_version:", "short version");
    }
    {
        ModelRequirements model = valid_model();
        model.min_runtime_version = "01.2.3";
        expect_invalid(validate_model_requirements(model), "min_runtime_version:", "leading zero");
    }
    {
        ModelRequirements model = valid_model();
        model.required_operators = {""};
        expect_invalid(validate_model_requirements(model), "required_operators:", "empty operator");
    }
    {
        ModelRequirements model = valid_model();
        model.required_device_features = {""};
        expect_invalid(validate_model_requirements(model), "required_device_features:",
                       "empty device feature");
    }
    {
        ModelRequirements model = valid_model();
        model.operators_known = Evidence{EvidenceState::Supported, ""};
        expect_invalid(validate_model_requirements(model), "operators_known:", "missing source");
    }
    {
        ModelRequirements model = valid_model();
        model.operators_known = make_evidence(EvidenceState::Unknown, "no approved extraction");
        expect_valid(validate_model_requirements(model), "explicit unknown operators_known");
    }
}

void test_spec_validation() {
    ModelRequirements model = valid_model();
    model.input_spec = make_spec(EF_DTYPE_FLOAT32, {});
    expect_invalid(validate_model_requirements(model), "input_spec:", "rank 0");

    model = valid_model();
    model.input_spec.rank = 9;
    expect_invalid(validate_model_requirements(model), "input_spec:", "rank 9");

    model = valid_model();
    model.input_spec.shape[2] = 0;
    expect_invalid(validate_model_requirements(model), "input_spec:", "dim 0");

    model = valid_model();
    model.input_spec.shape[3] = -1;
    expect_invalid(validate_model_requirements(model), "input_spec:", "negative dim");

    model = valid_model();
    model.input_spec = make_spec(EF_DTYPE_UNKNOWN, {1, 10});
    expect_invalid(validate_model_requirements(model), "input_spec:", "unknown dtype");

    model = valid_model();
    model.input_spec.byte_count += 4;
    expect_invalid(validate_model_requirements(model), "input_spec:", "byte mismatch");

    model = valid_model();
    model.input_spec.element_count = 0;
    model.input_spec.byte_count = 0;
    expect_invalid(validate_model_requirements(model), "input_spec:", "zero elements");

    model = valid_model();
    model.input_spec.element_count = 5;
    model.input_spec.byte_count = 20;
    expect_invalid(validate_model_requirements(model), "input_spec:", "count mismatch");

    model = valid_model();
    model.output_spec.rank = 0;
    expect_invalid(validate_model_requirements(model), "output_spec:", "bad output spec");

    // Float16 is a known dtype: a requirement may demand it even though the
    // current dtype policy does not support it. Support is decided on the
    // capability side, not in validation.
    model = valid_model();
    model.output_spec = make_spec(EF_DTYPE_FLOAT16, {1, 10});
    expect_valid(validate_model_requirements(model), "float16 requirement");
}

void test_runtime_capabilities() {
    expect_valid(validate_runtime_capabilities(valid_capabilities()), "valid capabilities");

    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.runtime_id.clear();
        expect_invalid(validate_runtime_capabilities(caps), "runtime_id:", "empty runtime_id");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.runtime_version.clear();
        expect_invalid(validate_runtime_capabilities(caps), "runtime_version:", "empty version");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.runtime_version = "release-1.5";
        expect_invalid(validate_runtime_capabilities(caps), "runtime_version:", "bad version");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.report_version.clear();
        expect_invalid(validate_runtime_capabilities(caps), "report_version:", "empty report");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.source.clear();
        expect_invalid(validate_runtime_capabilities(caps), "source:", "empty source");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.dtypes[99] = make_evidence(EvidenceState::Supported, "bogus");
        expect_invalid(validate_runtime_capabilities(caps), "dtypes:", "unknown dtype key");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.dtypes[EF_DTYPE_FLOAT32] = Evidence{EvidenceState::Supported, ""};
        expect_invalid(validate_runtime_capabilities(caps), "dtypes:", "dtypes missing source");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.formats[""] = make_evidence(EvidenceState::Supported, "x");
        expect_invalid(validate_runtime_capabilities(caps), "formats:", "empty format key");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.formats["onnx"] = Evidence{EvidenceState::Supported, ""};
        expect_invalid(validate_runtime_capabilities(caps), "formats:", "formats missing source");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.operators["x"] = Evidence{EvidenceState::Supported, ""};
        expect_invalid(validate_runtime_capabilities(caps), "operators:", "operators missing source");
    }
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.device_features["cpu"] = Evidence{EvidenceState::Supported, ""};
        expect_invalid(validate_runtime_capabilities(caps), "device_features:",
                       "device_features missing source");
    }
}

void test_lookups_use_unknown_for_missing_facts() {
    const RuntimeCapabilities caps = valid_capabilities();

    const Evidence f32 = lookup_dtype(caps, EF_DTYPE_FLOAT32);
    check(f32.state == EvidenceState::Supported, "reported dtype is not returned");

    const Evidence f16 = lookup_dtype(caps, EF_DTYPE_FLOAT16);
    check(f16.state == EvidenceState::Unknown, "missing dtype must be Unknown");
    check(f16.state != EvidenceState::Supported && f16.state != EvidenceState::Unsupported,
          "missing dtype coerced");
    expect_contains(f16.source, "executorch", "missing dtype provenance");
    expect_contains(f16.source, "r1", "missing dtype provenance");
    expect_contains(f16.source, "does not cover", "missing dtype provenance");

    const Evidence pte = lookup_format(caps, "pte");
    check(pte.state == EvidenceState::Supported, "reported format is not returned");

    const Evidence onnx = lookup_format(caps, "onnx");
    check(onnx.state == EvidenceState::Unknown, "missing format must be Unknown");
    expect_contains(onnx.source, "format onnx", "missing format provenance");

    const Evidence op = lookup_operator(caps, "aten::convolution");
    check(op.state == EvidenceState::Unknown, "missing operator must be Unknown");
    expect_contains(op.source, "operator aten::convolution", "missing operator provenance");

    const Evidence feature = lookup_device_feature(caps, "fp16");
    check(feature.state == EvidenceState::Unknown, "missing device feature must be Unknown");
    expect_contains(feature.source, "device feature fp16", "missing device feature provenance");
}

void test_device_profile() {
    DeviceProfile profile;
    profile.device_id = "host-macos-arm64";
    profile.source = "caller-supplied profile";
    expect_valid(validate_device_profile(profile), "valid device profile");

    profile.device_id.clear();
    expect_invalid(validate_device_profile(profile), "device_id:", "empty device id");
    profile.device_id = "host-macos-arm64";

    profile.source.clear();
    expect_invalid(validate_device_profile(profile), "source:", "empty profile source");
    profile.source = "caller-supplied profile";

    profile.features[""] = make_evidence(EvidenceState::Supported, "x");
    expect_invalid(validate_device_profile(profile), "features:", "empty feature key");

    profile.features.clear();
    profile.features["npu"] = Evidence{EvidenceState::Supported, ""};
    expect_invalid(validate_device_profile(profile), "features:", "feature missing source");

    profile.features["npu"] = make_evidence(EvidenceState::Supported, "device probe");
    expect_valid(validate_device_profile(profile), "valid feature evidence");
}

void test_describe_is_deterministic_and_complete() {
    CompatibilityResult result;
    result.outcome = CompatibilityOutcome::Unknown;
    result.reasons.push_back(Reason{
        "operator:X",
        Evidence{EvidenceState::Unknown, "executorch report r1 does not cover operator X"},
        true,
        "required operator X cannot be verified",
    });
    result.reasons.push_back(Reason{
        "device_feature:Y",
        Evidence{EvidenceState::Unsupported, "adapter report r2"},
        true,
        "device feature Y is unavailable",
    });

    const std::string text = describe(result);
    check(text.rfind("outcome: unknown", 0) == 0, "describe outcome line");
    expect_contains(text, "- [blocking] operator:X: observed=unknown", "describe reason 1");
    expect_contains(text, "source=executorch report r1 does not cover operator X", "describe source 1");
    expect_contains(text, "required operator X cannot be verified", "describe message 1");
    expect_contains(text, "- [blocking] device_feature:Y: observed=unsupported", "describe reason 2");
    expect_contains(text, "device feature Y is unavailable", "describe message 2");
    check(describe(result) == text, "describe is not deterministic");

    result.reasons[0].blocking = false;
    expect_contains(describe(result), "- [advisory] operator:X", "describe advisory line");
}

void test_worked_samples() {
    // (a) compatible sample: .pte + Float32 reported, no operator requirement.
    {
        ModelRequirements model = valid_model();
        model.min_runtime_version.clear();
        expect_valid(validate_model_requirements(model), "sample (a) model");

        const RuntimeCapabilities caps = valid_capabilities();
        expect_valid(validate_runtime_capabilities(caps), "sample (a) capabilities");
        check(lookup_format(caps, model.format).state == EvidenceState::Supported,
              "sample (a) format lookup");
        check(lookup_dtype(caps, model.input_spec.dtype).state == EvidenceState::Supported,
              "sample (a) dtype lookup");
        check(model.required_operators.empty() && model.required_device_features.empty(),
              "sample (a) expects no operator/device requirement");
    }

    // (b) operator requirement X with no evidence: Unknown, never Supported.
    {
        RuntimeCapabilities caps = valid_capabilities();
        const Evidence observed = lookup_operator(caps, "X");
        check(observed.state == EvidenceState::Unknown, "sample (b) status");
        expect_contains(observed.source, "operator X", "sample (b) provenance");
    }

    // (c) operator X explicitly unsupported: Unsupported with its reason.
    {
        RuntimeCapabilities caps = valid_capabilities();
        caps.operators["X"] = make_evidence(EvidenceState::Unsupported, "adapter report r1");
        const Evidence observed = lookup_operator(caps, "X");
        check(observed.state == EvidenceState::Unsupported, "sample (c) status");
        check(observed.source == "adapter report r1", "sample (c) provenance");
    }
}

}  // namespace

int main() {
    try {
        test_default_evidence();
        test_names();
        test_merge_table();
        test_make_evidence();
        test_parse_version();
        test_compare_version();
        test_normalize_names();
        test_model_requirements();
        test_spec_validation();
        test_runtime_capabilities();
        test_lookups_use_unknown_for_missing_facts();
        test_device_profile();
        test_describe_is_deterministic_and_complete();
        test_worked_samples();

        std::cout << "Compatibility data model test passed: tri-state evidence, version rules, "
                     "lookups, validation, describe, worked samples\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
