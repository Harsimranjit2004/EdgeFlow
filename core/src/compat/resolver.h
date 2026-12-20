#pragma once

#include <string>
#include <vector>

#include "compat/compatibility.h"

namespace edgeflow::compat {

// W4-A05 — one candidate's decision, keeping the report identity so a result can
// be reproduced and reviewed after a runtime upgrade.
struct CandidateDecision {
    std::string runtime_id;
    std::string runtime_version;
    std::string report_version;
    int priority = 0;
    CompatibilityResult result;
};

struct ResolutionResult {
    bool ok = false;
    std::string error;  // "<field>: <reason>" when !ok
    std::vector<CandidateDecision> eligible;  // ranked best-first
    std::vector<CandidateDecision> rejected;  // deterministic, same order key
};

// Side-effect-free resolution: validates requirements, device profile and every
// candidate record, evaluates each candidate (A04) and ranks only Compatible
// ones. Unknown is fail-closed ineligible. Ranking: priority descending, then
// runtime_id, runtime_version and report_version ascending — independent of
// candidate registration order. Never loads, warms or executes a model.
//
// ok == true with an empty `eligible` means no compatible candidate; `rejected`
// carries every candidate's diagnostics.
ResolutionResult resolve_candidates(
    const ModelRequirements& requirements,
    const std::vector<RuntimeCapabilities>& candidates,
    const DeviceProfile& device);

// Deterministic text for diagnostics/tests: eligible and rejected candidates
// with their reasons, or "resolution failed: <error>" when !ok.
std::string describe(const ResolutionResult& result);

}  // namespace edgeflow::compat
