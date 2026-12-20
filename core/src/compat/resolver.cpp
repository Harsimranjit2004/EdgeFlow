#include "compat/resolver.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

#include "compat/rules.h"

namespace edgeflow::compat {
namespace {

bool decision_before(const CandidateDecision& lhs, const CandidateDecision& rhs) {
    if (lhs.priority != rhs.priority) return lhs.priority > rhs.priority;
    if (lhs.runtime_id != rhs.runtime_id) return lhs.runtime_id < rhs.runtime_id;
    if (lhs.runtime_version != rhs.runtime_version) {
        return lhs.runtime_version < rhs.runtime_version;
    }
    return lhs.report_version < rhs.report_version;
}

}  // namespace

ResolutionResult resolve_candidates(const ModelRequirements& requirements,
                                    const std::vector<RuntimeCapabilities>& candidates,
                                    const DeviceProfile& device) {
    ResolutionResult result;

    const std::string requirements_error = validate_model_requirements(requirements);
    if (!requirements_error.empty()) {
        result.error = requirements_error;
        return result;
    }
    const std::string device_error = validate_device_profile(device);
    if (!device_error.empty()) {
        result.error = device_error;
        return result;
    }
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const std::string error = validate_runtime_capabilities(candidates[index]);
        if (!error.empty()) {
            result.error = "candidate[" + std::to_string(index) + "]: " + error;
            return result;
        }
    }

    result.eligible.reserve(candidates.size());
    for (const RuntimeCapabilities& capabilities : candidates) {
        CandidateDecision decision;
        decision.runtime_id = capabilities.runtime_id;
        decision.runtime_version = capabilities.runtime_version;
        decision.report_version = capabilities.report_version;
        decision.priority = capabilities.priority;
        decision.result = evaluate_candidate(requirements, capabilities, device);

        if (decision.result.outcome == CompatibilityOutcome::Compatible) {
            result.eligible.push_back(std::move(decision));
        } else {
            result.rejected.push_back(std::move(decision));
        }
    }

    std::sort(result.eligible.begin(), result.eligible.end(), decision_before);
    std::sort(result.rejected.begin(), result.rejected.end(), decision_before);
    result.ok = true;
    return result;
}

std::string describe(const ResolutionResult& result) {
    if (!result.ok) return "resolution failed: " + result.error;

    std::string text = "eligible: " + std::to_string(result.eligible.size()) +
                       ", rejected: " + std::to_string(result.rejected.size());
    for (const CandidateDecision& decision : result.eligible) {
        text += "\neligible candidate " + decision.runtime_id + " " + decision.runtime_version +
                " (" + decision.report_version + "), priority " + std::to_string(decision.priority);
    }
    for (const CandidateDecision& decision : result.rejected) {
        text += "\nrejected candidate " + decision.runtime_id + " " + decision.runtime_version +
                " (" + decision.report_version + "), outcome " +
                compatibility_outcome_name(decision.result.outcome);
        for (const Reason& reason : decision.result.reasons) {
            text += "\n  - " + reason.requirement + ": " +
                    evidence_state_name(reason.observed.state) + " (" + reason.observed.source +
                    ") - " + reason.message;
        }
    }
    return text;
}

}  // namespace edgeflow::compat
