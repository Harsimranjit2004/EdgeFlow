#pragma once

#include "compat/compatibility.h"

namespace edgeflow::compat {

// W4-A04 — evaluate one candidate runtime against validated requirements and
// device facts. Returns every blocking failure (not first-failure only):
// Unsupported dominates: any blocking Unsupported => Incompatible, else any
// blocking Unknown => Unknown (fail-closed), else Compatible.
//
// Preconditions (A01/ADR-0008 D4): requirements, capabilities and device facts
// already pass their validate_* functions. A malformed record is the caller's
// input error, not a runtime incompatibility, so it is never reported here.
CompatibilityResult evaluate_candidate(
    const ModelRequirements& requirements,
    const RuntimeCapabilities& capabilities,
    const DeviceProfile& device);

}  // namespace edgeflow::compat
