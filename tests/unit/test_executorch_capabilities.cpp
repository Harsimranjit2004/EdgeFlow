// W4-A02 — ExecuTorch capability report tests (ADR-0007).
//
// Built without ExecuTorch include directories on purpose: the report is pure
// EdgeFlow-owned data. Every claim must be backed by a source string; missing
// facts stay Unknown, never Supported and never Unsupported.
#include "adapter/executorch/executorch_capabilities.h"
#include "compat/compatibility.h"
#include "tensor/dtype.h"

#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

#ifndef EDGEFLOW_EXECUTORCH_VERSION
#define EDGEFLOW_EXECUTORCH_VERSION "1.5.0"
#endif

#ifndef EDGEFLOW_EXECUTORCH_COMMIT
#define EDGEFLOW_EXECUTORCH_COMMIT "unknown"
#endif

namespace {

using namespace edgeflow::compat;
using edgeflow::adapter::executorch::executorch_runtime_capabilities;
using edgeflow::adapter::executorch::make_executorch_capabilities;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_valid(const std::string& message, const char* what) {
    if (!message.empty()) {
        throw std::runtime_error(std::string(what) + ": unexpected validation error: " + message);
    }
}

void expect_contains(const std::string& text, const std::string& needle, const char* what) {
    if (text.find(needle) == std::string::npos) {
        throw std::runtime_error(std::string(what) + ": \"" + needle + "\" not found in \"" + text +
                                 "\"");
    }
}

template <typename Key>
bool same_map(const std::map<Key, Evidence>& lhs, const std::map<Key, Evidence>& rhs) {
    if (lhs.size() != rhs.size()) return false;
    auto left = lhs.begin();
    auto right = rhs.begin();
    for (; left != lhs.end(); ++left, ++right) {
        if (left->first != right->first) return false;
        if (left->second.state != right->second.state) return false;
        if (left->second.source != right->second.source) return false;
    }
    return true;
}

bool same_report(const RuntimeCapabilities& a, const RuntimeCapabilities& b) {
    return a.runtime_id == b.runtime_id && a.runtime_version == b.runtime_version &&
           a.report_version == b.report_version && a.source == b.source &&
           a.priority == b.priority && same_map(a.dtypes, b.dtypes) &&
           same_map(a.formats, b.formats) && same_map(a.operators, b.operators) &&
           same_map(a.device_features, b.device_features);
}

void test_validation() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    expect_valid(validate_runtime_capabilities(caps), "report validation");
}

void test_identity() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    const std::string version = EDGEFLOW_EXECUTORCH_VERSION;
    const std::string commit = EDGEFLOW_EXECUTORCH_COMMIT;

    check(caps.runtime_id == "executorch", "runtime_id");
    check(caps.runtime_version == version, "runtime_version does not match the build constant");
    RuntimeVersion parsed;
    check(parse_runtime_version(caps.runtime_version, parsed), "runtime_version must parse");

    const std::string short_commit = commit.substr(0, 8);
    check(caps.report_version == version + "+" + short_commit,
          "report_version must be derived from version + commit");
    expect_contains(caps.source, commit, "source must name the full commit");
    expect_contains(caps.source, "Debug", "source must say the archives are the Debug build");
}

void test_determinism() {
    const RuntimeCapabilities first = executorch_runtime_capabilities();
    const RuntimeCapabilities second = executorch_runtime_capabilities();
    check(same_report(first, second), "two report calls are not identical");
}

void test_formats() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    check(lookup_format(caps, "pte").state == EvidenceState::Supported, "pte must be supported");
    const Evidence onnx = lookup_format(caps, "onnx");
    check(onnx.state == EvidenceState::Unknown, "onnx must stay Unknown, not supported/unsupported");
}

void test_dtype_policy_drift_guard() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    for (ef_dtype_t dtype = EF_DTYPE_FLOAT32; dtype <= EF_DTYPE_BOOL; ++dtype) {
        const auto found = caps.dtypes.find(dtype);
        if (found == caps.dtypes.end()) {
            throw std::runtime_error("known dtype missing from the report: " +
                                     std::string(edgeflow::dtype_name(dtype)));
        }
        const EvidenceState expected = edgeflow::is_runtime_supported_dtype(dtype)
                                           ? EvidenceState::Supported
                                           : EvidenceState::Unsupported;
        if (found->second.state != expected) {
            throw std::runtime_error("report disagrees with is_runtime_supported_dtype for " +
                                     std::string(edgeflow::dtype_name(dtype)));
        }
    }
    check(lookup_dtype(caps, EF_DTYPE_FLOAT32).state == EvidenceState::Supported,
          "float32 must be supported");
    check(lookup_dtype(caps, EF_DTYPE_FLOAT16).state == EvidenceState::Unsupported,
          "float16 must be Unsupported under the current policy, not Unknown");
}

void test_operators_are_unknown() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    check(caps.operators.empty(), "operators map must be empty until an approved inventory exists");
    const Evidence convolution = lookup_operator(caps, "aten::convolution");
    check(convolution.state == EvidenceState::Unknown, "operator lookup must be Unknown");
    expect_contains(convolution.source, caps.report_version,
                    "operator provenance must name the report version");
    expect_contains(convolution.source, "aten::convolution", "operator provenance must name the key");
}

void test_device_features() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    check(lookup_device_feature(caps, "cpu").state == EvidenceState::Supported, "cpu supported");
    check(lookup_device_feature(caps, "gpu").state == EvidenceState::Unknown,
          "gpu must be Unknown (adapter cannot prove absence)");
    check(lookup_device_feature(caps, "npu").state == EvidenceState::Unknown, "npu must be Unknown");
    check(lookup_device_feature(caps, "dsp").state == EvidenceState::Unknown, "dsp must be Unknown");
}

void test_priority() {
    check(executorch_runtime_capabilities().priority == 0, "priority must default to 0");
}

void test_build_identity_sensitivity() {
    const RuntimeCapabilities base =
        make_executorch_capabilities("1.5.0", "aaaaaaaa00000000000000000000000000000000");
    const RuntimeCapabilities other_version =
        make_executorch_capabilities("1.5.1", "aaaaaaaa00000000000000000000000000000000");
    const RuntimeCapabilities other_commit =
        make_executorch_capabilities("1.5.0", "bbbbbbbb00000000000000000000000000000000");

    check(base.report_version != other_version.report_version,
          "a version change must change report_version");
    check(base.report_version != other_commit.report_version,
          "a commit change must change report_version");
    check(other_version.report_version != other_commit.report_version,
          "independent changes produced the same report_version");
    check(base.runtime_version == "1.5.0" && other_version.runtime_version == "1.5.1",
          "runtime_version is not the supplied version");
    expect_contains(base.source, "aaaaaaaa00000000000000000000000000000000",
                    "explicit commit must appear in the source");
}

void test_absent_adapter_is_not_all_capable() {
    const RuntimeCapabilities absent;
    const std::string error = validate_runtime_capabilities(absent);
    check(!error.empty(), "default capabilities must not validate");
    check(error.rfind("runtime_id:", 0) == 0, "default capabilities must fail on runtime_id");

    check(lookup_dtype(absent, EF_DTYPE_FLOAT32).state == EvidenceState::Unknown,
          "absent adapter: dtype must be Unknown");
    check(lookup_format(absent, "pte").state == EvidenceState::Unknown,
          "absent adapter: format must be Unknown");
    check(lookup_operator(absent, "aten::convolution").state == EvidenceState::Unknown,
          "absent adapter: operator must be Unknown");
    check(lookup_device_feature(absent, "cpu").state == EvidenceState::Unknown,
          "absent adapter: device feature must be Unknown");
}

void test_evidence_hygiene() {
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    check(!caps.dtypes.empty() && !caps.formats.empty() && !caps.device_features.empty(),
          "report is missing capability maps");

    for (const auto& entry : caps.dtypes) {
        const Evidence& evidence = entry.second;
        check(!evidence.source.empty(), "dtype entry has an empty source");
        if (evidence.state == EvidenceState::Supported) {
            expect_contains(evidence.source, "Test", "supported dtype must name its test evidence");
        }
    }
    for (const auto& entry : caps.formats) {
        check(!entry.second.source.empty(), "format entry has an empty source");
        if (entry.second.state == EvidenceState::Supported) {
            expect_contains(entry.second.source, "Test", "supported format must name its test");
        }
    }
    for (const auto& entry : caps.device_features) {
        check(!entry.second.source.empty(), "device feature entry has an empty source");
        if (entry.second.state == EvidenceState::Supported) {
            expect_contains(entry.second.source, "parity run",
                            "supported device feature must name its test evidence");
        }
    }
}

}  // namespace

int main() {
    try {
        test_validation();
        test_identity();
        test_determinism();
        test_formats();
        test_dtype_policy_drift_guard();
        test_operators_are_unknown();
        test_device_features();
        test_priority();
        test_build_identity_sensitivity();
        test_absent_adapter_is_not_all_capable();
        test_evidence_hygiene();

        std::cout << "ExecuTorch capability report test passed: identity, formats, dtype policy, "
                     "unknown operators, determinism\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
