// W4-A04 — compatibility rules tests (ADR-0008 D4–D8).
//
// Each predicate is exercised independently, then combined. Synthetic records
// only; malformed records are the caller's error, not evaluate_candidate's job.
#include "compat/rules.h"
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

ModelRequirements base_requirements() {
    ModelRequirements requirements;
    requirements.format = "pte";
    requirements.input_spec = make_spec(EF_DTYPE_FLOAT32, {1, 3, 32, 32});
    requirements.output_spec = make_spec(EF_DTYPE_FLOAT32, {1, 10});
    return requirements;
}

RuntimeCapabilities base_capabilities() {
    RuntimeCapabilities caps;
    caps.runtime_id = "executorch";
    caps.runtime_version = "1.5.0";
    caps.report_version = "1.5.0+985c1cec";
    caps.source = "adapter evidence";
    caps.formats["pte"] = make_evidence(EvidenceState::Supported, "format test");
    caps.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Supported, "parity test");
    return caps;
}

DeviceProfile base_device() {
    DeviceProfile device;
    device.device_id = "host-macos-arm64";
    device.source = "test profile";
    return device;
}

const Reason* find_reason(const CompatibilityResult& result, const std::string& requirement) {
    for (const Reason& reason : result.reasons) {
        if (reason.requirement == requirement) return &reason;
    }
    return nullptr;
}

void test_all_supported_is_compatible() {
    const CompatibilityResult result =
        evaluate_candidate(base_requirements(), base_capabilities(), base_device());
    check(result.outcome == CompatibilityOutcome::Compatible, "clean candidate must be Compatible");
    check(result.reasons.empty(), "Compatible candidate must have no reasons");
}

void test_format_predicate() {
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.formats["pte"] = make_evidence(EvidenceState::Unsupported, "format test");
        const CompatibilityResult result = evaluate_candidate(base_requirements(), caps, base_device());
        check(result.outcome == CompatibilityOutcome::Incompatible, "unsupported format outcome");
        check(result.reasons.size() == 1, "unsupported format reason count");
        const Reason& reason = result.reasons[0];
        check(reason.requirement == "format:pte", "format requirement label");
        check(reason.observed.state == EvidenceState::Unsupported, "format observed state");
        check(reason.blocking, "format reason must be blocking");
        check(reason.message.find("unsupported") != std::string::npos, "format message");
    }
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.formats.clear();
        const CompatibilityResult result = evaluate_candidate(base_requirements(), caps, base_device());
        check(result.outcome == CompatibilityOutcome::Unknown, "missing format evidence must be Unknown");
        check(result.reasons.size() == 1, "unknown format reason count");
        check(result.reasons[0].observed.state == EvidenceState::Unknown, "format observed Unknown");
        check(result.reasons[0].message.find("cannot be verified") != std::string::npos,
              "format unknown message");
    }
}

void test_runtime_version_predicate() {
    {
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.4.0";
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), base_device());
        check(result.outcome == CompatibilityOutcome::Compatible, "older min version must pass");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.5.0";
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), base_device());
        check(result.outcome == CompatibilityOutcome::Compatible, "equal version must pass");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.6.0";
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), base_device());
        check(result.outcome == CompatibilityOutcome::Incompatible, "newer min version must fail");
        check(result.reasons.size() == 1, "version reason count");
        check(result.reasons[0].requirement == "runtime_version", "version requirement label");
        check(result.reasons[0].observed.state == EvidenceState::Unsupported, "version observed");
        check(result.reasons[0].message.find("older than required 1.6.0") != std::string::npos,
              "version message");
    }
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.runtime_version = "not-a-version";
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.0.0";
        const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
        check(result.outcome == CompatibilityOutcome::Unknown, "unparseable version must be Unknown");
        check(result.reasons[0].requirement == "runtime_version", "unparseable version label");
        check(result.reasons[0].message.find("cannot be verified") != std::string::npos,
              "unparseable version message");
    }
    {
        // Defensive: malformed requirement version fails closed (validated callers never hit this).
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.2";
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), base_device());
        check(result.outcome == CompatibilityOutcome::Unknown, "malformed min version must be Unknown");
        check(result.reasons[0].observed.state == EvidenceState::Unknown, "malformed min evidence");
    }
}

void test_dtype_predicates() {
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Unsupported, "policy");
        const CompatibilityResult result = evaluate_candidate(base_requirements(), caps, base_device());
        check(result.outcome == CompatibilityOutcome::Incompatible, "unsupported dtype outcome");
        check(find_reason(result, "dtype:input") != nullptr, "input dtype reason missing");
        check(find_reason(result, "dtype:output") != nullptr, "output dtype reason missing");
        check(result.reasons.size() == 2, "both dtype reasons expected");
    }
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.dtypes.clear();
        const CompatibilityResult result = evaluate_candidate(base_requirements(), caps, base_device());
        check(result.outcome == CompatibilityOutcome::Unknown, "missing dtype evidence must be Unknown");
        check(find_reason(result, "dtype:input") != nullptr &&
                  find_reason(result, "dtype:output") != nullptr,
              "missing dtype reasons");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.output_spec = make_spec(EF_DTYPE_FLOAT16, {1, 10});
        RuntimeCapabilities caps = base_capabilities();
        caps.dtypes[EF_DTYPE_FLOAT16] = make_evidence(EvidenceState::Unsupported, "core policy");
        const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
        check(result.outcome == CompatibilityOutcome::Incompatible, "output dtype outcome");
        check(find_reason(result, "dtype:input") == nullptr, "input dtype must not be flagged");
        check(find_reason(result, "dtype:output") != nullptr, "output dtype reason missing");
    }
}

void test_operator_predicates() {
    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "manifest list");
        requirements.required_operators = {"conv2d"};
        RuntimeCapabilities caps = base_capabilities();
        caps.operators["conv2d"] = make_evidence(EvidenceState::Supported, "op test");
        const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
        check(result.outcome == CompatibilityOutcome::Compatible, "supported operator must pass");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "manifest list");
        requirements.required_operators = {"conv2d"};
        RuntimeCapabilities caps = base_capabilities();
        const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
        check(result.outcome == CompatibilityOutcome::Unknown, "missing operator evidence must be Unknown");
        const Reason* reason = find_reason(result, "operator:conv2d");
        check(reason != nullptr, "operator reason missing");
        check(reason->observed.state == EvidenceState::Unknown, "operator observed Unknown");
        check(reason->message.find("cannot be verified") != std::string::npos, "operator message");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "manifest list");
        requirements.required_operators = {"conv2d", "matmul"};
        RuntimeCapabilities caps = base_capabilities();
        caps.operators["conv2d"] = make_evidence(EvidenceState::Supported, "op test");
        caps.operators["matmul"] = make_evidence(EvidenceState::Unsupported, "op test");
        const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
        check(result.outcome == CompatibilityOutcome::Incompatible, "unsupported operator outcome");
        check(find_reason(result, "operator:conv2d") == nullptr, "supported operator must not be flagged");
        check(find_reason(result, "operator:matmul") != nullptr, "unsupported operator reason missing");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = Evidence{EvidenceState::Unsupported, "manifest evidence"};
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), base_device());
        check(result.outcome == CompatibilityOutcome::Incompatible,
              "unsupported operators_known evidence outcome");
        check(find_reason(result, "operators_known") != nullptr, "operators_known reason missing");
    }
}

void test_device_feature_predicate() {
    {
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        DeviceProfile device = base_device();
        device.features["npu"] = make_evidence(EvidenceState::Supported, "profile probe");
        RuntimeCapabilities caps = base_capabilities();
        caps.device_features["npu"] = make_evidence(EvidenceState::Supported, "runtime report");
        const CompatibilityResult result = evaluate_candidate(requirements, caps, device);
        check(result.outcome == CompatibilityOutcome::Compatible, "supported device feature outcome");
    }
    {
        // Profile says the device has npu, but the runtime report does not cover
        // it: the merged fact stays Unknown (unknown is not support).
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        DeviceProfile device = base_device();
        device.features["npu"] = make_evidence(EvidenceState::Supported, "profile probe");
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), device);
        check(result.outcome == CompatibilityOutcome::Unknown,
              "profile-only feature support must not be Compatible");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        DeviceProfile device = base_device();
        device.features["npu"] = make_evidence(EvidenceState::Unsupported, "profile probe");
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), device);
        check(result.outcome == CompatibilityOutcome::Incompatible, "unsupported feature outcome");
        const Reason* reason = find_reason(result, "device_feature:npu");
        check(reason != nullptr, "device feature reason missing");
        check(reason->observed.state == EvidenceState::Unsupported, "feature observed state");
        check(reason->message.find("unsupported") != std::string::npos, "feature message");
    }
    {
        // Neither the profile nor the runtime report covers the feature -> Unknown.
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        const CompatibilityResult result =
            evaluate_candidate(requirements, base_capabilities(), base_device());
        check(result.outcome == CompatibilityOutcome::Unknown, "missing feature evidence outcome");
        const Reason* reason = find_reason(result, "device_feature:npu");
        check(reason != nullptr && reason->observed.state == EvidenceState::Unknown,
              "missing feature reason");
        check(reason->observed.source.find("profile:") != std::string::npos &&
                  reason->observed.source.find("runtime:") != std::string::npos,
              "merged device evidence must show both sources");
    }
    {
        // Runtime reports cpu Supported, but the profile does not mention it:
        // the merge rule keeps Unknown (unknown is not support).
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"cpu"};
        RuntimeCapabilities caps = base_capabilities();
        caps.device_features["cpu"] = make_evidence(EvidenceState::Supported, "host parity run");
        const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
        check(result.outcome == CompatibilityOutcome::Unknown,
              "profile missing a feature must not become Supported");
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"cpu"};
        RuntimeCapabilities caps = base_capabilities();
        caps.device_features["cpu"] = make_evidence(EvidenceState::Supported, "host parity run");
        DeviceProfile device = base_device();
        device.features["cpu"] = make_evidence(EvidenceState::Supported, "profile probe");
        const CompatibilityResult result = evaluate_candidate(requirements, caps, device);
        check(result.outcome == CompatibilityOutcome::Compatible, "feature supported by both sides");
    }
}

void test_multiple_failures_are_all_reported() {
    ModelRequirements requirements = base_requirements();
    requirements.format = "onnx";
    requirements.operators_known = make_evidence(EvidenceState::Supported, "manifest list");
    requirements.required_operators = {"conv2d"};
    requirements.output_spec = make_spec(EF_DTYPE_FLOAT16, {1, 10});

    RuntimeCapabilities caps = base_capabilities();
    caps.formats["onnx"] = make_evidence(EvidenceState::Unsupported, "format report");
    caps.dtypes[EF_DTYPE_FLOAT16] = make_evidence(EvidenceState::Unsupported, "dtype report");
    // operators map empty -> conv2d Unknown

    const CompatibilityResult result = evaluate_candidate(requirements, caps, base_device());
    check(result.outcome == CompatibilityOutcome::Incompatible,
          "Unsupported must dominate Unknown in the outcome");
    check(result.reasons.size() == 3, "all blocking failures must be reported");
    check(find_reason(result, "format:onnx") != nullptr, "format reason missing");
    check(find_reason(result, "dtype:output") != nullptr, "dtype reason missing");
    check(find_reason(result, "operator:conv2d") != nullptr, "operator reason missing");
    check(find_reason(result, "operator:conv2d")->observed.state == EvidenceState::Unknown,
          "operator reason must stay Unknown in the list");
}

}  // namespace

int main() {
    try {
        test_all_supported_is_compatible();
        test_format_predicate();
        test_runtime_version_predicate();
        test_dtype_predicates();
        test_operator_predicates();
        test_device_feature_predicate();
        test_multiple_failures_are_all_reported();

        std::cout << "Compatibility rules test passed: format, version, dtype, operators, device "
                     "features, merged device evidence, multi-failure reporting\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
