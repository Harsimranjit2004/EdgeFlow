// W4-A06 — compatibility conformance matrix (ADR-0008 D11).
//
// Table-driven requirement-to-test matrix: format, runtime version, operators,
// dtypes, device features, unknown facts, ranking, no-match. Also checks
// candidate-order permutation stability and the TinyCNN metadata case against
// the real A02 capability report (metadata compatibility only — W3 parity is the
// runtime correctness gate).
#include "adapter/executorch/executorch_capabilities.h"
#include "compat/resolver.h"
#include "compat/rules.h"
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
using edgeflow::adapter::executorch::executorch_runtime_capabilities;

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
    caps.report_version = "1.5.0+matrix";
    caps.source = "matrix test report";
    caps.formats["pte"] = make_evidence(EvidenceState::Supported, "matrix format fact");
    caps.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Supported, "matrix dtype fact");
    return caps;
}

DeviceProfile base_device() {
    DeviceProfile device;
    device.device_id = "host-macos-arm64";
    device.source = "matrix test profile";
    return device;
}

bool has_reason(const CompatibilityResult& result, const std::string& requirement,
                EvidenceState state) {
    for (const Reason& reason : result.reasons) {
        if (reason.requirement == requirement && reason.observed.state == state) return true;
    }
    return false;
}

struct MatrixRow {
    std::string name;
    ModelRequirements requirements;
    RuntimeCapabilities capabilities;
    DeviceProfile device;
    CompatibilityOutcome expected;
    std::vector<std::string> expected_reason_prefixes;
};

std::vector<MatrixRow> matrix_rows() {
    std::vector<MatrixRow> rows;

    rows.push_back({"format supported", base_requirements(), base_capabilities(), base_device(),
                    CompatibilityOutcome::Compatible, {}});

    {
        RuntimeCapabilities caps = base_capabilities();
        caps.formats["pte"] = make_evidence(EvidenceState::Unsupported, "matrix format fact");
        rows.push_back({"format unsupported", base_requirements(), caps, base_device(),
                        CompatibilityOutcome::Incompatible, {"format:"}});
    }
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.formats.clear();
        rows.push_back({"format unknown", base_requirements(), caps, base_device(),
                        CompatibilityOutcome::Unknown, {"format:"}});
    }

    {
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.4.0";
        rows.push_back({"version below candidate", requirements, base_capabilities(), base_device(),
                        CompatibilityOutcome::Compatible, {}});
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.5.0";
        rows.push_back({"version equal", requirements, base_capabilities(), base_device(),
                        CompatibilityOutcome::Compatible, {}});
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.min_runtime_version = "1.6.0";
        rows.push_back({"version above candidate", requirements, base_capabilities(), base_device(),
                        CompatibilityOutcome::Incompatible, {"runtime_version"}});
    }

    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "matrix manifest");
        requirements.required_operators = {"conv2d"};
        RuntimeCapabilities caps = base_capabilities();
        caps.operators["conv2d"] = make_evidence(EvidenceState::Supported, "matrix op fact");
        rows.push_back({"operator present", requirements, caps, base_device(),
                        CompatibilityOutcome::Compatible, {}});
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "matrix manifest");
        requirements.required_operators = {"conv2d"};
        rows.push_back({"operator missing from report", requirements, base_capabilities(),
                        base_device(), CompatibilityOutcome::Unknown, {"operator:conv2d"}});
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "matrix manifest");
        requirements.required_operators = {"conv2d"};
        RuntimeCapabilities caps = base_capabilities();
        caps.operators["conv2d"] = make_evidence(EvidenceState::Unsupported, "matrix op fact");
        rows.push_back({"operator unsupported", requirements, caps, base_device(),
                        CompatibilityOutcome::Incompatible, {"operator:conv2d"}});
    }

    {
        RuntimeCapabilities caps = base_capabilities();
        caps.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Unsupported, "matrix dtype");
        rows.push_back({"dtype unsupported", base_requirements(), caps, base_device(),
                        CompatibilityOutcome::Incompatible, {"dtype:input", "dtype:output"}});
    }
    {
        RuntimeCapabilities caps = base_capabilities();
        caps.dtypes.clear();
        rows.push_back({"dtype evidence missing", base_requirements(), caps, base_device(),
                        CompatibilityOutcome::Unknown, {"dtype:input", "dtype:output"}});
    }

    {
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        DeviceProfile device = base_device();
        device.features["npu"] = make_evidence(EvidenceState::Supported, "matrix profile");
        RuntimeCapabilities caps = base_capabilities();
        caps.device_features["npu"] = make_evidence(EvidenceState::Supported, "matrix runtime");
        rows.push_back({"device feature supported", requirements, caps, device,
                        CompatibilityOutcome::Compatible, {}});
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        DeviceProfile device = base_device();
        device.features["npu"] = make_evidence(EvidenceState::Unsupported, "matrix profile");
        rows.push_back({"device feature unsupported", requirements, base_capabilities(), device,
                        CompatibilityOutcome::Incompatible, {"device_feature:npu"}});
    }
    {
        ModelRequirements requirements = base_requirements();
        requirements.required_device_features = {"npu"};
        rows.push_back({"device feature unknown", requirements, base_capabilities(), base_device(),
                        CompatibilityOutcome::Unknown, {"device_feature:npu"}});
    }

    {
        // operators_known explicitly Unsupported -> Incompatible reason.
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = Evidence{EvidenceState::Unsupported, "manifest evidence"};
        rows.push_back({"operators_known unsupported", requirements, base_capabilities(),
                        base_device(), CompatibilityOutcome::Incompatible, {"operators_known"}});
    }
    {
        // Guide worked example: .pte + float32 true, operator X unknown, feature
        // Y false -> ineligible with both reasons.
        ModelRequirements requirements = base_requirements();
        requirements.operators_known = make_evidence(EvidenceState::Supported, "matrix manifest");
        requirements.required_operators = {"X"};
        requirements.required_device_features = {"Y"};
        DeviceProfile device = base_device();
        device.features["Y"] = make_evidence(EvidenceState::Unsupported, "matrix profile");
        rows.push_back({"operator unknown + feature false", requirements, base_capabilities(),
                        device, CompatibilityOutcome::Incompatible,
                        {"operator:X", "device_feature:Y"}});
    }

    return rows;
}

void test_matrix_rows() {
    for (const MatrixRow& row : matrix_rows()) {
        const CompatibilityResult result =
            evaluate_candidate(row.requirements, row.capabilities, row.device);
        if (result.outcome != row.expected) {
            throw std::runtime_error("matrix row '" + row.name + "': wrong outcome");
        }
        if (result.reasons.size() != row.expected_reason_prefixes.size()) {
            throw std::runtime_error("matrix row '" + row.name + "': wrong reason count, got " +
                                     describe(result));
        }
        for (const std::string& prefix : row.expected_reason_prefixes) {
            bool found = false;
            for (const Reason& reason : result.reasons) {
                if (reason.requirement.rfind(prefix, 0) == 0) {
                    found = true;
                    check(reason.blocking, "row reason must be blocking");
                    check(!reason.message.empty(), "row reason message empty");
                    break;
                }
            }
            if (!found) {
                throw std::runtime_error("matrix row '" + row.name + "': missing reason prefix " +
                                         prefix);
            }
        }
        // Unknown never passes as a mandatory requirement.
        if (result.outcome == CompatibilityOutcome::Compatible) {
            check(result.reasons.empty(), "compatible row must have no blocking reasons");
        }
        // Deterministic text for this row.
        check(describe(result) == describe(result), "row describe is not deterministic");
    }
}

void test_unknown_never_passes_and_false_rejects() {
    const CompatibilityResult unknown_operator = evaluate_candidate(
        [] {
            ModelRequirements requirements = base_requirements();
            requirements.operators_known = make_evidence(EvidenceState::Supported, "manifest");
            requirements.required_operators = {"X"};
            return requirements;
        }(),
        base_capabilities(), base_device());
    check(unknown_operator.outcome == CompatibilityOutcome::Unknown,
          "unknown mandatory operator must be Unknown");
    check(has_reason(unknown_operator, "operator:X", EvidenceState::Unknown),
          "unknown operator reason missing");

    RuntimeCapabilities caps = base_capabilities();
    caps.formats["pte"] = make_evidence(EvidenceState::Unsupported, "matrix report");
    const CompatibilityResult unsupported = evaluate_candidate(base_requirements(), caps,
                                                               base_device());
    check(unsupported.outcome == CompatibilityOutcome::Incompatible,
          "explicit false must reject");
    check(has_reason(unsupported, "format:pte", EvidenceState::Unsupported),
          "unsupported format reason missing");
}

RuntimeCapabilities candidate(const std::string& id, int priority) {
    RuntimeCapabilities caps = base_capabilities();
    caps.runtime_id = id;
    caps.report_version = "1.5.0+" + id;
    caps.priority = priority;
    return caps;
}

void test_permutation_stability() {
    std::vector<RuntimeCapabilities> candidates{
        candidate("delta", 1), candidate("alpha", 5), candidate("charlie", 5), candidate("bravo", 1)};

    std::vector<std::size_t> order{0, 1, 2, 3};
    std::string reference;
    int permutations = 0;
    do {
        std::vector<RuntimeCapabilities> arranged;
        for (const std::size_t index : order) arranged.push_back(candidates[index]);
        const ResolutionResult result =
            resolve_candidates(base_requirements(), arranged, base_device());
        check(result.ok && result.eligible.size() == 4, "permutation resolution");
        const std::string text = describe(result);
        if (permutations == 0) reference = text;
        if (text != reference) throw std::runtime_error("permutation changed the resolution");
        ++permutations;
    } while (std::next_permutation(order.begin(), order.end()));

    check(permutations == 24, "expected all 24 permutations");

    // Expected order: alpha (5, alpha) < charlie (5, charlie) < bravo (1) < delta (1)
    // within priority 1: bravo < delta.
    std::vector<RuntimeCapabilities> arranged{
        candidate("delta", 1), candidate("alpha", 5), candidate("charlie", 5), candidate("bravo", 1)};
    const ResolutionResult result = resolve_candidates(base_requirements(), arranged, base_device());
    const std::vector<std::string> expected = {"alpha", "charlie", "bravo", "delta"};
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (result.eligible[index].runtime_id != expected[index]) {
            throw std::runtime_error("ranking order wrong at index " + std::to_string(index));
        }
    }
}

void test_no_match_diagnostics() {
    RuntimeCapabilities bad = candidate("other", 10);
    bad.formats["pte"] = make_evidence(EvidenceState::Unsupported, "matrix format fact");
    bad.dtypes[EF_DTYPE_FLOAT32] = make_evidence(EvidenceState::Unsupported, "matrix dtype fact");

    const ResolutionResult result =
        resolve_candidates(base_requirements(), {bad}, base_device());
    check(result.ok, "no-match resolution must be ok");
    check(result.eligible.empty(), "no candidate may win");
    check(result.rejected.size() == 1, "rejected diagnostics expected");
    const std::string text = describe(result);
    if (text.find("format:pte") == std::string::npos ||
        text.find("dtype:input") == std::string::npos ||
        text.find("unsupported") == std::string::npos) {
        throw std::runtime_error("no-match diagnostics incomplete:\n" + text);
    }
}

void test_tinycnn_metadata_against_real_report() {
    // Metadata compatibility only: the real A02 report, no model execution.
    const RuntimeCapabilities caps = executorch_runtime_capabilities();
    ModelRequirements requirements = base_requirements();
    requirements.model_identity = "tinycnn.pte";
    requirements.operators_known = make_evidence(EvidenceState::Unknown,
                                                 "no approved operator extraction exists");

    const ResolutionResult result =
        resolve_candidates(requirements, {caps}, base_device());
    if (!result.ok) {
        throw std::runtime_error("TinyCNN metadata resolution failed: " + result.error);
    }
    check(result.eligible.size() == 1 && result.rejected.empty(),
          "TinyCNN metadata must resolve to the executorch candidate");
    check(result.eligible[0].runtime_id == "executorch", "wrong runtime selected");

    // Same model but with an operator requirement: the real report has no
    // operator inventory, so the candidate must be Unknown (fail-closed).
    ModelRequirements requiring_operator = requirements;
    requiring_operator.operators_known =
        make_evidence(EvidenceState::Supported, "manifest operator list from approved extraction");
    requiring_operator.required_operators = {"aten::convolution"};
    const ResolutionResult unknown =
        resolve_candidates(requiring_operator, {caps}, base_device());
    check(unknown.ok && unknown.eligible.empty() && unknown.rejected.size() == 1,
          "TinyCNN with operator requirement must not resolve");
    check(unknown.rejected[0].result.outcome == CompatibilityOutcome::Unknown,
          "operator requirement without inventory must be Unknown");

    std::cout << "capability snapshot: " << caps.report_version << "\n";
}

}  // namespace

int main() {
    try {
        test_matrix_rows();
        test_unknown_never_passes_and_false_rejects();
        test_permutation_stability();
        test_no_match_diagnostics();
        test_tinycnn_metadata_against_real_report();

        std::cout << "Compatibility matrix test passed: 16 rows, permutation stability (24 orders), "
                     "no-match diagnostics, TinyCNN vs real report\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
