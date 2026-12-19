#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include <edgeflow/ef_types.h>
#include "tensor/tensor_spec.h"


// W4 — Compatibility Resolver vocabulary (ADR-0006).
//
// Internal C++17 value types only: nothing here may reach core/include/edgeflow/
// or the C ABI. "Unknown is not support": every capability fact is an Evidence
// with provenance, a missing map key stays Unknown through the lookup helpers,
// and records are plain values copied for one resolution attempt.

namespace edgeflow::compat {

// Tri-state evidence. Default is Unknown — a fact exists only when someone
// reports it together with where it came from.
enum class EvidenceState {
    Unknown,
    Supported,
    Unsupported,
};

enum class CompatibilityOutcome {
    Compatible,
    Incompatible,
    Unknown,
};

struct Evidence {
    EvidenceState state = EvidenceState::Unknown;
    std::string source = "not reported";
};

// What a verified model descriptor / manifest claims. Requirements are derived
// from metadata only; nothing here proves the model loads, runs correctly or
// fits in memory (W3 / W5 own those gates).
struct ModelRequirements {
    std::string model_identity;       // preserved verbatim; empty = not supplied
    std::string format;               // required, lowercase ASCII [a-z0-9]
    std::string min_runtime_version;  // "" = no constraint; else MAJOR.MINOR.PATCH
    std::vector<std::string> required_operators;
    Evidence operators_known;  // Unknown = no approved extraction exists yet
    std::vector<std::string> required_device_features;
    TensorSpec input_spec;
    TensorSpec output_spec;
};

// Evidence a runtime/adapter reports about itself. Every capability is an
// Evidence map entry; an absent key is Unknown via the lookup helpers.
struct RuntimeCapabilities {
    std::string runtime_id;
    std::string runtime_version;  // MAJOR.MINOR.PATCH
    std::string report_version;   // bumped whenever reported evidence changes
    std::string source;
    std::map<ef_dtype_t, Evidence> dtypes;
    std::map<std::string, Evidence> formats;
    std::map<std::string, Evidence> operators;
    std::map<std::string, Evidence> device_features;
    int priority = 0;  // declared preference for ranking; not a measured score
};

// Caller-supplied device facts. W4 never probes hardware and never fabricates a
// missing fact; absent features resolve to Unknown.
struct DeviceProfile {
    std::string device_id;
    std::string source;
    std::map<std::string, Evidence> features;
};

// Why a requirement produced its outcome. `blocking` marks reasons that keep a
// candidate out; `message` names the requirement, the observed state and source.
struct Reason {
    std::string requirement;
    Evidence observed;
    bool blocking = true;
    std::string message;
};

// `Compatible` means metadata says the runtime can be *attempted* — not that
// the model loads, runs correctly or fits in memory.
struct CompatibilityResult {
    CompatibilityOutcome outcome = CompatibilityOutcome::Unknown;
    std::vector<Reason> reasons;
};

struct RuntimeVersion {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;
};

const char* evidence_state_name(EvidenceState state) noexcept;
const char* compatibility_outcome_name(CompatibilityOutcome outcome) noexcept;

// Fail-closed merge: Unsupported > Unknown > Supported. Unknown is never coerced
// into either direction.
EvidenceState merge_evidence(EvidenceState a, EvidenceState b) noexcept;

// Throws std::invalid_argument when state != Unknown and source is empty;
// substitutes "not reported" when state == Unknown and source is empty.
Evidence make_evidence(EvidenceState state, std::string source);

// Strict MAJOR.MINOR.PATCH: three dot-separated numeric parts, digits only, no
// sign, no leading zeros except the literal "0", each fits uint32_t. On failure
// returns false and leaves `out` untouched.
bool parse_runtime_version(std::string_view text, RuntimeVersion& out) noexcept;
int compare_runtime_version(const RuntimeVersion& lhs, const RuntimeVersion& rhs) noexcept;

// Sort + unique, used before validating requirement name lists.
void normalize_names(std::vector<std::string>& names);

// Missing key => Unknown with a source naming the report that does not cover it.
Evidence lookup_dtype(const RuntimeCapabilities& capabilities, ef_dtype_t dtype);
Evidence lookup_format(const RuntimeCapabilities& capabilities, const std::string& format);
Evidence lookup_operator(const RuntimeCapabilities& capabilities, const std::string& name);
Evidence lookup_device_feature(const RuntimeCapabilities& capabilities, const std::string& name);

// "" when valid; otherwise "<field>: <reason>" naming the first failing field.
// No exceptions and no new ef_status_t values.
std::string validate_model_requirements(const ModelRequirements& requirements);
std::string validate_runtime_capabilities(const RuntimeCapabilities& capabilities);
std::string validate_device_profile(const DeviceProfile& profile);

// Deterministic multi-line text: "outcome: <name>" then one line per reason.
std::string describe(const CompatibilityResult& result);

}
