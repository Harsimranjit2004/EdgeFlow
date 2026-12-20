#include "resource/budget.h"

#include <limits>
#include <string>

namespace edgeflow::resource {
namespace {

// Checks one optional signal; returns "" or "<field>: <reason>".
std::string validate_signal(const char* name, const BudgetSignal& signal) {
    if (!signal.available) return {};
    if (signal.bytes == 0) return std::string(name) + ": available signal must be positive";
    if (signal.source.empty()) return std::string(name) + ": source required";
    return {};
}

// floor(effective * percent / 100) without overflowing for any effective value.
std::uint64_t percent_of(std::uint64_t value, unsigned percent) noexcept {
    return (value / 100u) * percent + ((value % 100u) * percent) / 100u;
}

std::string append_term(const std::string& terms, const std::string& term) {
    return terms.empty() ? term : terms + ", " + term;
}

}  // namespace

BudgetResult compute_budget(const BudgetInputs& inputs) {
    BudgetResult result;

    const std::string configured_error = validate_signal("configured", inputs.configured);
    if (!configured_error.empty()) {
        result.error = configured_error;
        return result;
    }
    const std::string profile_error = validate_signal("profile", inputs.profile);
    if (!profile_error.empty()) {
        result.error = profile_error;
        return result;
    }
    const std::string advisory_error = validate_signal("advisory", inputs.advisory);
    if (!advisory_error.empty()) {
        result.error = advisory_error;
        return result;
    }

    if (inputs.advisory.available && inputs.safety_reserve >= inputs.advisory.bytes) {
        result.error = "safety_reserve: must be smaller than the advisory cap";
        return result;
    }
    if (!inputs.configured.available && !inputs.profile.available && !inputs.advisory.available) {
        result.error = "budget: no usable limit signal (configured/profile/advisory all unavailable)";
        return result;
    }

    BudgetSnapshot snapshot;
    snapshot.has_configured = inputs.configured.available;
    snapshot.has_profile = inputs.profile.available;
    snapshot.has_advisory = inputs.advisory.available;
    snapshot.configured = inputs.configured.available ? inputs.configured.bytes : 0;
    snapshot.profile = inputs.profile.available ? inputs.profile.bytes : 0;
    snapshot.advisory = inputs.advisory.available ? inputs.advisory.bytes : 0;
    snapshot.safety_reserve = inputs.safety_reserve;

    std::uint64_t effective = std::numeric_limits<std::uint64_t>::max();
    std::string terms;
    if (inputs.configured.available) {
        effective = inputs.configured.bytes;
        terms = append_term(terms, "configured=" + std::to_string(inputs.configured.bytes));
    }
    if (inputs.advisory.available) {
        const std::uint64_t advisory_term = inputs.advisory.bytes - inputs.safety_reserve;
        if (advisory_term < effective) effective = advisory_term;
        terms = append_term(terms, "advisory-reserve=" + std::to_string(advisory_term));
    }
    if (inputs.profile.available) {
        if (inputs.profile.bytes < effective) effective = inputs.profile.bytes;
        terms = append_term(terms, "profile=" + std::to_string(inputs.profile.bytes));
    }

    snapshot.effective = effective;
    snapshot.formula = "min(" + terms + ") = " + std::to_string(effective);
    snapshot.pressure_reductions = 0;

    result.ok = true;
    result.snapshot = std::move(snapshot);
    return result;
}

BudgetResult tighten_for_pressure(const BudgetSnapshot& current, unsigned percent_reduction) {
    BudgetResult result;
    if (percent_reduction > 100u) {
        result.error = "percent_reduction: must be 0..100";
        return result;
    }

    const std::uint64_t reduction = percent_of(current.effective, percent_reduction);
    BudgetSnapshot tightened = current;
    tightened.effective = current.effective - reduction;
    tightened.pressure_reductions = current.pressure_reductions + 1;
    tightened.formula = current.formula + "; pressure -" + std::to_string(percent_reduction) +
                        "% -> " + std::to_string(tightened.effective);

    result.ok = true;
    result.snapshot = std::move(tightened);
    return result;
}

}  // namespace edgeflow::resource
