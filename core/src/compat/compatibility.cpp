#include "compat/compatibility.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "tensor/dtype.h"

namespace edgeflow::compat {
namespace {

bool is_lower_alnum(std::string_view text) noexcept {
    if (text.empty()) return false;
    for (const char character : text) {
        const bool digit = character >= '0' && character <= '9';
        const bool lower = character >= 'a' && character <= 'z';
        if (!digit && !lower) return false;
    }
    return true;
}

// One MAJOR/MINOR/PATCH component: digits only, no sign, no leading zeros
// except the literal "0", and must fit in uint32_t.
bool parse_version_part(std::string_view part, std::uint32_t& out) noexcept {
    if (part.empty()) return false;
    if (part.size() > 1 && part.front() == '0') return false;

    std::uint64_t value = 0;
    for (const char character : part) {
        if (character < '0' || character > '9') return false;
        value = value * 10 + static_cast<std::uint64_t>(character - '0');
        if (value > std::numeric_limits<std::uint32_t>::max()) return false;
    }
    out = static_cast<std::uint32_t>(value);
    return true;
}

// An Evidence may only claim a state when it names where the claim came from.
// Unknown is allowed to carry the default "not reported" source.
bool evidence_source_valid(const Evidence& evidence) noexcept {
    return evidence.state == EvidenceState::Unknown || !evidence.source.empty();
}

std::string validate_spec(const std::string& field, const TensorSpec& spec) {
    if (!is_known_dtype(spec.dtype)) return field + ": unknown dtype";
    if (spec.rank < 1 || spec.rank > EF_MAX_TENSOR_RANK) return field + ": rank must be 1..8";
    if (spec.element_count == 0) return field + ": element_count must be positive";

    std::size_t product = 1;
    for (std::uint32_t index = 0; index < spec.rank; ++index) {
        if (spec.shape[index] <= 0) {
            return field + ": shape[" + std::to_string(index) + "] must be positive";
        }
        const std::size_t dimension = static_cast<std::size_t>(spec.shape[index]);
        if (product > std::numeric_limits<std::size_t>::max() / dimension) {
            return field + ": shape is too large";
        }
        product *= dimension;
    }
    if (product != spec.element_count) {
        return field + ": element_count does not match shape";
    }

    const std::size_t element_size = dtype_size(spec.dtype);
    if (spec.element_count > std::numeric_limits<std::size_t>::max() / element_size) {
        return field + ": byte_count overflows";
    }
    if (spec.byte_count != spec.element_count * element_size) {
        return field + ": byte_count does not match dtype";
    }
    return {};
}

// The one place a missing capability fact is turned into evidence: it stays
// Unknown and names the report that did not cover it (ADR-0006 D7).
Evidence missing_evidence(
    const RuntimeCapabilities& capabilities,
    std::string_view kind,
    std::string_view key) {
    std::string source = capabilities.runtime_id;
    source += " report ";
    source += capabilities.report_version;
    source += " does not cover ";
    source += kind;
    source += " ";
    source += key;
    return Evidence{EvidenceState::Unknown, std::move(source)};
}

const Evidence* find_evidence(
    const std::map<std::string, Evidence>& facts,
    const std::string& key) noexcept {
    const auto found = facts.find(key);
    return found == facts.end() ? nullptr : &found->second;
}

std::string validate_evidence_map(
    const std::string& field,
    const std::map<std::string, Evidence>& facts) {
    for (const auto& entry : facts) {
        if (entry.first.empty()) return field + ": key must be non-empty";
        if (!evidence_source_valid(entry.second)) return field + ": source required";
    }
    return {};
}

}  // namespace

const char* evidence_state_name(EvidenceState state) noexcept {
    switch (state) {
        case EvidenceState::Supported:
            return "supported";
        case EvidenceState::Unsupported:
            return "unsupported";
        case EvidenceState::Unknown:
        default:
            return "unknown";
    }
}

const char* compatibility_outcome_name(CompatibilityOutcome outcome) noexcept {
    switch (outcome) {
        case CompatibilityOutcome::Compatible:
            return "compatible";
        case CompatibilityOutcome::Incompatible:
            return "incompatible";
        case CompatibilityOutcome::Unknown:
        default:
            return "unknown";
    }
}

EvidenceState merge_evidence(EvidenceState a, EvidenceState b) noexcept {
    if (a == EvidenceState::Unsupported || b == EvidenceState::Unsupported) {
        return EvidenceState::Unsupported;
    }
    if (a == EvidenceState::Unknown || b == EvidenceState::Unknown) {
        return EvidenceState::Unknown;
    }
    return EvidenceState::Supported;
}

Evidence make_evidence(EvidenceState state, std::string source) {
    if (state != EvidenceState::Unknown && source.empty()) {
        throw std::invalid_argument("evidence source required");
    }
    if (state == EvidenceState::Unknown && source.empty()) {
        source = "not reported";
    }
    return Evidence{state, std::move(source)};
}

bool parse_runtime_version(std::string_view text, RuntimeVersion& out) noexcept {
    std::string_view parts[3];
    std::size_t count = 0;
    std::size_t start = 0;
    for (std::size_t index = 0; index <= text.size(); ++index) {
        if (index == text.size() || text[index] == '.') {
            if (count >= 3) return false;
            parts[count++] = text.substr(start, index - start);
            start = index + 1;
        }
    }
    if (count != 3) return false;

    RuntimeVersion parsed;
    if (!parse_version_part(parts[0], parsed.major) ||
        !parse_version_part(parts[1], parsed.minor) ||
        !parse_version_part(parts[2], parsed.patch)) {
        return false;
    }
    out = parsed;
    return true;
}

int compare_runtime_version(const RuntimeVersion& lhs, const RuntimeVersion& rhs) noexcept {
    if (lhs.major != rhs.major) return lhs.major < rhs.major ? -1 : 1;
    if (lhs.minor != rhs.minor) return lhs.minor < rhs.minor ? -1 : 1;
    if (lhs.patch != rhs.patch) return lhs.patch < rhs.patch ? -1 : 1;
    return 0;
}

void normalize_names(std::vector<std::string>& names) {
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
}

Evidence lookup_dtype(const RuntimeCapabilities& capabilities, ef_dtype_t dtype) {
    const auto found = capabilities.dtypes.find(dtype);
    if (found != capabilities.dtypes.end()) return found->second;
    return missing_evidence(capabilities, "dtype", dtype_name(dtype));
}

Evidence lookup_format(const RuntimeCapabilities& capabilities, const std::string& format) {
    const Evidence* evidence = find_evidence(capabilities.formats, format);
    return evidence != nullptr ? *evidence : missing_evidence(capabilities, "format", format);
}

Evidence lookup_operator(const RuntimeCapabilities& capabilities, const std::string& name) {
    const Evidence* evidence = find_evidence(capabilities.operators, name);
    return evidence != nullptr ? *evidence : missing_evidence(capabilities, "operator", name);
}

Evidence lookup_device_feature(const RuntimeCapabilities& capabilities, const std::string& name) {
    const Evidence* evidence = find_evidence(capabilities.device_features, name);
    return evidence != nullptr ? *evidence : missing_evidence(capabilities, "device feature", name);
}

std::string validate_model_requirements(const ModelRequirements& requirements) {
    if (requirements.format.empty()) return "format: required";
    if (!is_lower_alnum(requirements.format)) {
        return "format: must be lowercase ASCII letters and digits";
    }
    if (!requirements.min_runtime_version.empty()) {
        RuntimeVersion parsed;
        if (!parse_runtime_version(requirements.min_runtime_version, parsed)) {
            return "min_runtime_version: expected MAJOR.MINOR.PATCH";
        }
    }
    for (const std::string& name : requirements.required_operators) {
        if (name.empty()) return "required_operators: entries must be non-empty";
    }
    if (!evidence_source_valid(requirements.operators_known)) {
        return "operators_known: source required";
    }
    for (const std::string& name : requirements.required_device_features) {
        if (name.empty()) return "required_device_features: entries must be non-empty";
    }
    const std::string input = validate_spec("input_spec", requirements.input_spec);
    if (!input.empty()) return input;
    return validate_spec("output_spec", requirements.output_spec);
}

std::string validate_runtime_capabilities(const RuntimeCapabilities& capabilities) {
    if (capabilities.runtime_id.empty()) return "runtime_id: required";
    if (capabilities.runtime_version.empty()) return "runtime_version: required";
    {
        RuntimeVersion parsed;
        if (!parse_runtime_version(capabilities.runtime_version, parsed)) {
            return "runtime_version: expected MAJOR.MINOR.PATCH";
        }
    }
    if (capabilities.report_version.empty()) return "report_version: required";
    if (capabilities.source.empty()) return "source: required";

    for (const auto& entry : capabilities.dtypes) {
        if (!is_known_dtype(entry.first)) return "dtypes: unknown dtype key";
        if (!evidence_source_valid(entry.second)) return "dtypes: source required";
    }
    const std::string formats = validate_evidence_map("formats", capabilities.formats);
    if (!formats.empty()) return formats;
    const std::string operators = validate_evidence_map("operators", capabilities.operators);
    if (!operators.empty()) return operators;
    return validate_evidence_map("device_features", capabilities.device_features);
}

std::string validate_device_profile(const DeviceProfile& profile) {
    if (profile.device_id.empty()) return "device_id: required";
    if (profile.source.empty()) return "source: required";
    return validate_evidence_map("features", profile.features);
}

std::string describe(const CompatibilityResult& result) {
    std::string text = "outcome: ";
    text += compatibility_outcome_name(result.outcome);
    for (const Reason& reason : result.reasons) {
        text += "\n- [";
        text += reason.blocking ? "blocking" : "advisory";
        text += "] ";
        text += reason.requirement;
        text += ": observed=";
        text += evidence_state_name(reason.observed.state);
        text += " source=";
        text += reason.observed.source;
        text += " — ";
        text += reason.message;
    }
    return text;
}

}  // namespace edgeflow::compat
