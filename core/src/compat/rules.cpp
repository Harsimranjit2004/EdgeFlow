#include "compat/rules.h"

#include <string>
#include <utility>

#include "tensor/dtype.h"

namespace edgeflow::compat {
namespace {

// Records a blocking reason unless the observed fact is Supported. `label`
// describes the requirement in plain words; the message names the outcome.
void add_blocking(CompatibilityResult& result, const std::string& requirement,
                  const Evidence& observed, const std::string& label) {
    if (observed.state == EvidenceState::Supported) return;

    std::string message = label;
    if (observed.state == EvidenceState::Unsupported) {
        message += " is unsupported by the candidate";
    } else {
        message += " cannot be verified: report does not cover it";
    }
    result.reasons.push_back(Reason{requirement, observed, true, std::move(message)});
}

// Device facts come from the caller profile and the runtime report; both sides
// are merged with the fail-closed rule and both sources stay visible.
Evidence device_feature_evidence(const DeviceProfile& device,
                                 const RuntimeCapabilities& capabilities,
                                 const std::string& name) {
    Evidence profile_fact{EvidenceState::Unknown,
                          device.device_id + " profile does not cover device feature " + name};
    const auto found = device.features.find(name);
    if (found != device.features.end()) profile_fact = found->second;

    const Evidence runtime_fact = lookup_device_feature(capabilities, name);
    const EvidenceState merged = merge_evidence(profile_fact.state, runtime_fact.state);
    return Evidence{merged, "profile: " + profile_fact.source + "; runtime: " + runtime_fact.source};
}

}  // namespace

CompatibilityResult evaluate_candidate(const ModelRequirements& requirements,
                                       const RuntimeCapabilities& capabilities,
                                       const DeviceProfile& device) {
    CompatibilityResult result;

    // 1. model format
    {
        const Evidence observed = lookup_format(capabilities, requirements.format);
        add_blocking(result, "format:" + requirements.format, observed,
                     "required format '" + requirements.format + "'");
    }

    // 2. minimum runtime version
    if (!requirements.min_runtime_version.empty()) {
        RuntimeVersion required_version;
        RuntimeVersion candidate_version;
        if (!parse_runtime_version(requirements.min_runtime_version, required_version)) {
            result.reasons.push_back(Reason{
                "runtime_version",
                Evidence{EvidenceState::Unknown,
                         "min_runtime_version is not MAJOR.MINOR.PATCH"},
                true,
                "required runtime version cannot be compared"});
        } else if (!parse_runtime_version(capabilities.runtime_version, candidate_version)) {
            result.reasons.push_back(Reason{
                "runtime_version",
                Evidence{EvidenceState::Unknown,
                         capabilities.runtime_id + " report " + capabilities.report_version +
                             " has unparseable runtime_version"},
                true,
                "required runtime version cannot be verified: candidate version is unparseable"});
        } else if (compare_runtime_version(candidate_version, required_version) < 0) {
            result.reasons.push_back(Reason{
                "runtime_version",
                Evidence{EvidenceState::Unsupported,
                         "runtime " + capabilities.runtime_id + " " +
                             capabilities.runtime_version},
                true,
                "runtime version " + capabilities.runtime_version + " is older than required " +
                    requirements.min_runtime_version});
        }
    }

    // 3. tensor dtypes (shape validity stays on the requirement side, D8)
    {
        const Evidence input = lookup_dtype(capabilities, requirements.input_spec.dtype);
        add_blocking(result, "dtype:input", input,
                     std::string("required input dtype ") + dtype_name(requirements.input_spec.dtype));
        const Evidence output = lookup_dtype(capabilities, requirements.output_spec.dtype);
        add_blocking(result, "dtype:output", output,
                     std::string("required output dtype ") +
                         dtype_name(requirements.output_spec.dtype));
    }

    // 4. operator requirements
    if (requirements.operators_known.state == EvidenceState::Unsupported) {
        add_blocking(result, "operators_known", requirements.operators_known,
                     "operator requirement evidence");
    }
    for (const std::string& name : requirements.required_operators) {
        const Evidence observed = lookup_operator(capabilities, name);
        add_blocking(result, "operator:" + name, observed, "required operator '" + name + "'");
    }

    // 5. device eligibility (not resource admission — W5 owns budgets)
    for (const std::string& name : requirements.required_device_features) {
        const Evidence observed = device_feature_evidence(device, capabilities, name);
        add_blocking(result, "device_feature:" + name, observed,
                     "required device feature '" + name + "'");
    }

    // Unsupported dominates Unknown; Unknown is fail-closed (never Compatible).
    bool any_unsupported = false;
    bool any_unknown = false;
    for (const Reason& reason : result.reasons) {
        if (reason.observed.state == EvidenceState::Unsupported) any_unsupported = true;
        if (reason.observed.state == EvidenceState::Unknown) any_unknown = true;
    }
    if (any_unsupported) {
        result.outcome = CompatibilityOutcome::Incompatible;
    } else if (any_unknown) {
        result.outcome = CompatibilityOutcome::Unknown;
    } else {
        result.outcome = CompatibilityOutcome::Compatible;
    }
    return result;
}

}  // namespace edgeflow::compat
