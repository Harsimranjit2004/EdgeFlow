#pragma once

#include <string>
#include <vector>

#include "compat/compatibility.h"

namespace edgeflow::compat {

// W4-A03 — verified model metadata as a caller supplies it: manifest fields plus
// the tensor contract derived from W3 method metadata. Artifact integrity and
// signature checks belong to M2; W4 consumes verified metadata only.
//
// An identity may come from the manifest, from the artifact/W3 metadata, or
// both; when both are present they must agree or extraction is refused so one
// model version is never resolved and a different one loaded later.
struct ModelDescriptor {
    std::string model_identity;     // identity claimed by the manifest (optional)
    std::string verified_identity;  // identity confirmed from artifact/W3 metadata (optional)
    std::string format;
    std::string min_runtime_version;  // "" = no constraint declared
    std::vector<std::string> required_operators;
    // True only when an approved extraction produced required_operators. Without
    // it the operator requirement stays Unknown — never an invented empty set.
    bool operator_inventory_declared = false;
    std::vector<std::string> required_device_features;
    TensorSpec input_spec;
    TensorSpec output_spec;
};

struct RequirementExtraction {
    bool ok = false;
    ModelRequirements requirements;
    std::string error;  // "<field>: <reason>" when !ok
};

// Normalises the name lists, refuses contradictory metadata (two different
// identities, an operator list without a declared inventory) and validates the
// result with validate_model_requirements. No exceptions; no new status codes.
RequirementExtraction extract_model_requirements(const ModelDescriptor& descriptor);

}  // namespace edgeflow::compat
