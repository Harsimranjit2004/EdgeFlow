#pragma once

#include <cstdint>
#include <string>

namespace edgeflow::resource {

// W5-A02 — effective accounting budget and safety headroom (ADR-0009 D8–D9).
//
// effective = min(configured, advisory - safety_reserve, profile) over the
// signals that are actually available. An unavailable signal is not zero and
// not unlimited; with no usable signal at all the budget is an error. These are
// accounting units, not a hard cap on process RSS.

struct BudgetSignal {
    bool available = false;
    std::uint64_t bytes = 0;
    std::string source;  // provenance: who measured/reported this signal
};

struct BudgetInputs {
    BudgetSignal configured;  // application/engine configured cap
    BudgetSignal profile;     // device/profile cap
    BudgetSignal advisory;    // OS/advisor cap that the safety reserve is held against
    std::uint64_t safety_reserve = 0;  // headroom subtracted from the advisory signal only
};

struct BudgetSnapshot {
    bool has_configured = false;
    bool has_profile = false;
    bool has_advisory = false;
    std::uint64_t configured = 0;
    std::uint64_t profile = 0;
    std::uint64_t advisory = 0;
    std::uint64_t safety_reserve = 0;
    std::uint64_t effective = 0;
    std::uint32_t pressure_reductions = 0;
    std::string formula;  // human-readable arithmetic for review
};

struct BudgetResult {
    bool ok = false;
    std::string error;  // "<field>: <reason>" when !ok
    BudgetSnapshot snapshot;
};

// Validates the inputs (available signals must be positive with a source,
// reserve must be smaller than an available advisory cap, at least one signal
// must be usable) and computes the effective budget.
BudgetResult compute_budget(const BudgetInputs& inputs);

// Monotone step-down for worsening pressure: new effective never exceeds the
// current one. percent_reduction must be 0..100. No existing accounting is
// released; only future admission is tightened.
BudgetResult tighten_for_pressure(const BudgetSnapshot& current, unsigned percent_reduction);

}  // namespace edgeflow::resource
