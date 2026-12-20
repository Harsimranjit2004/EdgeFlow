// W4-A05 — candidate resolution tests (ADR-0008 D9–D10).
//
// Deterministic ranking, fail-closed Unknown, "no compatible candidate" with
// diagnostics and record validation. Synthetic records only.
#include "compat/resolver.h"
#include "tensor/dtype.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace edgeflow::compat;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_contains(const std::string& text, const std::string& needle, const char* what) {
    if (text.find(needle) == std::string::npos) {
        throw std::runtime_error(std::string(what) + ": \"" + needle + "\" not found in:\n" + text);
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

ModelRequirements base_requirements() {
    ModelRequirements requirements;
    requirements.format = "pte";
    requirements.input_spec = make_spec(EF_DTYPE_FLOAT32, {1, 3, 32, 32});
    requirements.output_spec = make_spec(EF_DTYPE_FLOAT32, {1, 10});
    return requirements;
}

DeviceProfile host_profile() {
    DeviceProfile device;
    device.device_id = "host-macos-arm64";
    device.source = "test profile";
    return device;
}

RuntimeCapabilities candidate(const std::string& id,
                              const std::string& version,
                              int priority,
                              const std::string& report = "") {
    RuntimeCapabilities caps;
    caps.runtime_id = id;
    caps.runtime_version = version;
    caps.report_version = report.empty() ? (version + "+abc") : report;
    caps.source = "test report";
    caps.formats["pte"] = make_evidence(EvidenceState::Supported, "format test");
    caps.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Supported, "parity test");
    caps.priority = priority;
    return caps;
}

std::vector<std::string> eligible_ids(const ResolutionResult& result) {
    std::vector<std::string> ids;
    for (const CandidateDecision& decision : result.eligible) ids.push_back(decision.runtime_id);
    return ids;
}

void test_zero_candidates() {
    const ResolutionResult result =
        resolve_candidates(base_requirements(), {}, host_profile());
    check(result.ok, "empty candidate list must resolve");
    check(result.error.empty(), "no error on empty candidate list");
    check(result.eligible.empty() && result.rejected.empty(), "empty list must stay empty");
    expect_contains(describe(result), "eligible: 0, rejected: 0", "empty describe");
}

void test_single_compatible_candidate() {
    const ResolutionResult result =
        resolve_candidates(base_requirements(), {candidate("executorch", "1.5.0", 3, "r1")},
                           host_profile());
    check(result.ok, "single candidate must resolve");
    check(result.eligible.size() == 1 && result.rejected.empty(), "single eligible candidate");
    const CandidateDecision& decision = result.eligible[0];
    check(decision.runtime_id == "executorch", "runtime id not preserved");
    check(decision.runtime_version == "1.5.0", "runtime version not preserved");
    check(decision.report_version == "r1", "report version not preserved");
    check(decision.priority == 3, "priority not preserved");
    check(decision.result.outcome == CompatibilityOutcome::Compatible, "outcome");
}

void test_priority_ranking() {
    const ResolutionResult result = resolve_candidates(
        base_requirements(),
        {candidate("aaa", "1.0.0", 1), candidate("bbb", "1.0.0", 10), candidate("ccc", "1.0.0", 5)},
        host_profile());
    check(result.ok, "priority resolution");
    const std::vector<std::string> ids = eligible_ids(result);
    check(ids.size() == 3 && ids[0] == "bbb" && ids[1] == "ccc" && ids[2] == "aaa",
          "priority ordering wrong");
}

void test_tie_break_is_registration_independent() {
    const RuntimeCapabilities alpha = candidate("alpha", "1.0.0", 0);
    const RuntimeCapabilities beta = candidate("beta", "1.0.0", 0);
    const RuntimeCapabilities gamma = candidate("gamma", "1.0.0", 0);

    const ResolutionResult forward =
        resolve_candidates(base_requirements(), {beta, alpha, gamma}, host_profile());
    const ResolutionResult reversed =
        resolve_candidates(base_requirements(), {gamma, alpha, beta}, host_profile());
    check(forward.ok && reversed.ok, "tie resolution");
    const std::vector<std::string> expected = {"alpha", "beta", "gamma"};
    check(eligible_ids(forward) == expected, "forward tie order");
    check(eligible_ids(reversed) == expected, "reverse tie order");
    check(describe(forward) == describe(reversed), "describe must not depend on input order");
}

void test_report_version_tie_break() {
    const ResolutionResult result = resolve_candidates(
        base_requirements(),
        {candidate("executorch", "1.5.0", 0, "r2"), candidate("executorch", "1.5.0", 0, "r1")},
        host_profile());
    check(result.ok, "report tie resolution");
    check(result.eligible.size() == 2, "both reports eligible");
    check(result.eligible[0].report_version == "r1" && result.eligible[1].report_version == "r2",
          "report_version ascending tie-break");
}

void test_all_incompatible_no_silent_choice() {
    RuntimeCapabilities first = candidate("aaa", "1.0.0", 100);
    first.formats["pte"] = make_evidence(EvidenceState::Unsupported, "format report");
    RuntimeCapabilities second = candidate("bbb", "1.0.0", 50);
    second.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Unsupported, "dtype report");

    const ResolutionResult result =
        resolve_candidates(base_requirements(), {first, second}, host_profile());
    check(result.ok, "all-rejected resolution must still be ok");
    check(result.eligible.empty(), "no candidate may be chosen silently");
    check(result.rejected.size() == 2, "both candidates must be reported rejected");
    for (const CandidateDecision& decision : result.rejected) {
        check(decision.result.outcome == CompatibilityOutcome::Incompatible,
              "rejected outcome must be Incompatible");
        check(!decision.result.reasons.empty(), "rejected candidate needs reasons");
    }
    // Rejected ordering also follows priority desc: aaa (100) before bbb (50).
    check(result.rejected[0].runtime_id == "aaa" && result.rejected[1].runtime_id == "bbb",
          "rejected ordering");
}

void test_unknown_required_fact_is_rejected_fail_closed() {
    ModelRequirements requirements = base_requirements();
    requirements.required_operators = {"aten::convolution"};
    // Operator extraction was declared, so requirements carry Supported
    // operators_known with a source; build the same record through validation.
    requirements.operators_known =
        make_evidence(EvidenceState::Supported, "manifest operator list from approved extraction");

    const ResolutionResult result = resolve_candidates(
        requirements, {candidate("executorch", "1.5.0", 10)}, host_profile());
    check(result.ok, "unknown requirement resolution");
    check(result.eligible.empty(), "Unknown candidate must not be eligible");
    check(result.rejected.size() == 1, "unknown candidate must be rejected");
    const CandidateDecision& decision = result.rejected[0];
    check(decision.result.outcome == CompatibilityOutcome::Unknown, "rejected outcome Unknown");
    check(decision.result.reasons.size() == 1, "reason count");
    check(decision.result.reasons[0].requirement == "operator:aten::convolution", "operator label");
    check(decision.result.reasons[0].observed.state == EvidenceState::Unknown, "observed Unknown");
}

void test_invalid_inputs_fail_with_field_error() {
    {
        ModelRequirements requirements = base_requirements();
        requirements.format.clear();
        const ResolutionResult result =
            resolve_candidates(requirements, {candidate("executorch", "1.5.0", 0)}, host_profile());
        check(!result.ok, "invalid requirements must fail");
        check(result.error.rfind("format:", 0) == 0, "requirements error must name the field");
    }
    {
        DeviceProfile device = host_profile();
        device.device_id.clear();
        const ResolutionResult result =
            resolve_candidates(base_requirements(), {candidate("executorch", "1.5.0", 0)}, device);
        check(!result.ok, "invalid device must fail");
        check(result.error.rfind("device_id:", 0) == 0, "device error must name the field");
    }
    {
        RuntimeCapabilities broken = candidate("executorch", "1.5.0", 0);
        broken.runtime_id.clear();
        const ResolutionResult result =
            resolve_candidates(base_requirements(), {candidate("ok", "1.0.0", 0), broken},
                               host_profile());
        check(!result.ok, "invalid candidate must fail");
        check(result.error.rfind("candidate[1]: runtime_id:", 0) == 0,
              "candidate error must name index and field");
    }
}

void test_mixed_eligible_and_rejected() {
    RuntimeCapabilities good = candidate("executorch", "1.5.0", 10);
    RuntimeCapabilities bad = candidate("other", "1.5.0", 20);
    bad.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Unsupported, "dtype report");

    const ResolutionResult result =
        resolve_candidates(base_requirements(), {bad, good}, host_profile());
    check(result.ok, "mixed resolution");
    check(eligible_ids(result) == std::vector<std::string>{"executorch"}, "only good is eligible");
    check(result.rejected.size() == 1 && result.rejected[0].runtime_id == "other",
          "bad candidate rejected");

    const std::string text = describe(result);
    expect_contains(text, "eligible: 1, rejected: 1", "describe counts");
    expect_contains(text, "eligible candidate executorch 1.5.0", "describe eligible line");
    expect_contains(text, "rejected candidate other 1.5.0", "describe rejected line");
    expect_contains(text, "dtype:input", "describe reason requirement");
    check(describe(result) == text, "describe is not deterministic");
}

void test_describe_failure_and_determinism() {
    ModelRequirements requirements = base_requirements();
    requirements.format.clear();
    const ResolutionResult failed = resolve_candidates(requirements, {}, host_profile());
    expect_contains(describe(failed), "resolution failed: format: required", "failure describe");

    const ResolutionResult first = resolve_candidates(
        base_requirements(), {candidate("executorch", "1.5.0", 0), candidate("aaa", "1.0.0", 0)},
        host_profile());
    const ResolutionResult second = first;
    check(describe(first) == describe(second), "repeated describe differs");
}

void test_resolution_does_not_mutate_inputs() {
    const RuntimeCapabilities caps = candidate("executorch", "1.5.0", 4, "r9");
    const ModelRequirements requirements = base_requirements();
    const DeviceProfile device = host_profile();

    (void)resolve_candidates(requirements, {caps}, device);
    check(caps.runtime_id == "executorch" && caps.runtime_version == "1.5.0" &&
              caps.report_version == "r9" && caps.priority == 4 && caps.formats.size() == 1 &&
              caps.operators.empty(),
          "input capabilities were mutated");
    check(requirements.format == "pte" && requirements.required_operators.empty(),
          "input requirements were mutated");
    check(device.features.empty(), "input device profile was mutated");
}

}  // namespace

int main() {
    try {
        test_zero_candidates();
        test_single_compatible_candidate();
        test_priority_ranking();
        test_tie_break_is_registration_independent();
        test_report_version_tie_break();
        test_all_incompatible_no_silent_choice();
        test_unknown_required_fact_is_rejected_fail_closed();
        test_invalid_inputs_fail_with_field_error();
        test_mixed_eligible_and_rejected();
        test_describe_failure_and_determinism();
        test_resolution_does_not_mutate_inputs();

        std::cout << "Candidate resolution test passed: ranking, tie-break, rejection reasons, "
                     "validation, determinism\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
