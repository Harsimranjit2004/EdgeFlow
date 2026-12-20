#include "compat/requirements.h"

#include <utility>

namespace edgeflow::compat {

RequirementExtraction extract_model_requirements(const ModelDescriptor& descriptor) {
    RequirementExtraction result;

    if (!descriptor.model_identity.empty() && !descriptor.verified_identity.empty() &&
        descriptor.model_identity != descriptor.verified_identity) {
        result.error = "model_identity: manifest identity and verified artifact identity differ";
        return result;
    }
    if (!descriptor.required_operators.empty() && !descriptor.operator_inventory_declared) {
        result.error =
            "required_operators: cannot declare operators without an approved operator extraction";
        return result;
    }

    ModelRequirements requirements;
    requirements.model_identity = !descriptor.model_identity.empty()
                                      ? descriptor.model_identity
                                      : descriptor.verified_identity;
    requirements.format = descriptor.format;
    requirements.min_runtime_version = descriptor.min_runtime_version;

    requirements.required_operators = descriptor.required_operators;
    normalize_names(requirements.required_operators);
    requirements.operators_known =
        descriptor.operator_inventory_declared
            ? make_evidence(EvidenceState::Supported,
                            "manifest operator list from approved extraction")
            : make_evidence(EvidenceState::Unknown, "no approved operator extraction exists");

    requirements.required_device_features = descriptor.required_device_features;
    normalize_names(requirements.required_device_features);

    // Plain copies: the requirement record never retains anything from a
    // tensor descriptor (ADR-0006 D4).
    requirements.input_spec = descriptor.input_spec;
    requirements.output_spec = descriptor.output_spec;

    const std::string error = validate_model_requirements(requirements);
    if (!error.empty()) {
        result.error = error;
        return result;
    }

    result.ok = true;
    result.requirements = std::move(requirements);
    return result;
}

}  // namespace edgeflow::compat
