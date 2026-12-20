// W5-A02 — effective budget and safety headroom tests (ADR-0009 D8–D9).
//
// Formula worked example, provenance rules, missing-signal behavior and
// monotone pressure step-down.
#include "resource/budget.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace edgeflow::resource;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_contains(const std::string& text, const std::string& needle, const char* what) {
    if (text.find(needle) == std::string::npos) {
        throw std::runtime_error(std::string(what) + ": \"" + needle + "\" not found in \"" + text +
                                 "\"");
    }
}

BudgetSignal signal(std::uint64_t bytes, const std::string& source) {
    BudgetSignal value;
    value.available = true;
    value.bytes = bytes;
    value.source = source;
    return value;
}

BudgetResult budget_of(const BudgetInputs& inputs) {
    const BudgetResult result = compute_budget(inputs);
    if (!result.ok) throw std::runtime_error("unexpected budget error: " + result.error);
    return result;
}

void expect_error(const BudgetInputs& inputs, const std::string& prefix, const char* what) {
    const BudgetResult result = compute_budget(inputs);
    if (result.ok) throw std::runtime_error(std::string(what) + ": expected failure");
    if (result.error.rfind(prefix, 0) != 0) {
        throw std::runtime_error(std::string(what) + ": expected error starting \"" + prefix +
                                 "\", got \"" + result.error + "\"");
    }
}

void test_worked_example() {
    BudgetInputs inputs;
    inputs.configured = signal(512, "engine config");
    inputs.advisory = signal(480, "os advisory");
    inputs.profile = signal(448, "device profile");
    inputs.safety_reserve = 64;

    const BudgetResult result = compute_budget(inputs);
    check(result.ok, "worked example must compute");
    check(result.snapshot.effective == 416, "min(512, 480 - 64, 448) = 416");
    check(result.snapshot.has_configured && result.snapshot.has_advisory &&
              result.snapshot.has_profile,
          "availability flags");
    check(result.snapshot.configured == 512 && result.snapshot.advisory == 480 &&
              result.snapshot.profile == 448 && result.snapshot.safety_reserve == 64,
          "input values recorded");
    expect_contains(result.snapshot.formula, "configured=512", "formula configured term");
    expect_contains(result.snapshot.formula, "advisory-reserve=416", "formula advisory term");
    expect_contains(result.snapshot.formula, "profile=448", "formula profile term");
    expect_contains(result.snapshot.formula, "= 416", "formula result");
}

void test_single_signals() {
    {
        BudgetInputs inputs;
        inputs.configured = signal(100, "engine config");
        const BudgetResult result = budget_of(inputs);
        check(result.snapshot.effective == 100, "configured only");
        check(result.snapshot.formula == "min(configured=100) = 100", "configured formula");
    }
    {
        BudgetInputs inputs;
        inputs.profile = signal(90, "device profile");
        const BudgetResult result = budget_of(inputs);
        check(result.snapshot.effective == 90, "profile only");
    }
    {
        BudgetInputs inputs;
        inputs.advisory = signal(100, "os advisory");
        inputs.safety_reserve = 25;
        const BudgetResult result = budget_of(inputs);
        check(result.snapshot.effective == 75, "advisory minus reserve");
    }
    {
        // The reserve is only held against the advisory cap; without an
        // advisory signal the configured cap is assumed to include headroom.
        BudgetInputs inputs;
        inputs.configured = signal(100, "engine config");
        inputs.safety_reserve = 25;
        const BudgetResult result = budget_of(inputs);
        check(result.snapshot.effective == 100, "reserve without advisory must not be subtracted");
    }
}

void test_missing_signals_are_not_zero_or_unlimited() {
    {
        BudgetInputs inputs;
        expect_error(inputs, "budget:", "no usable signal");
    }
    {
        BudgetInputs inputs;
        inputs.configured = signal(0, "engine config");
        expect_error(inputs, "configured:", "zero configured");
    }
    {
        BudgetInputs inputs;
        inputs.profile = signal(10, "device profile");
        inputs.advisory.available = true;  // available but bytes zero
        expect_error(inputs, "advisory:", "zero advisory");
    }
    {
        BudgetInputs inputs;
        inputs.configured = signal(10, "engine config");
        inputs.profile.available = true;  // available but no source
        inputs.profile.bytes = 10;
        expect_error(inputs, "profile:", "missing source");
    }
    {
        // An unavailable advisory signal is simply ignored: effective is the
        // configured cap, never unlimited and never zero.
        BudgetInputs inputs;
        inputs.configured = signal(128, "engine config");
        inputs.advisory.available = false;
        inputs.advisory.bytes = 9999;  // must be ignored while unavailable
        const BudgetResult result = budget_of(inputs);
        check(result.snapshot.effective == 128, "unavailable advisory must be ignored");
        check(!result.snapshot.has_advisory, "availability must be recorded");
    }
}

void test_invalid_reserve() {
    {
        BudgetInputs inputs;
        inputs.advisory = signal(64, "os advisory");
        inputs.safety_reserve = 64;
        expect_error(inputs, "safety_reserve:", "reserve equal to advisory");
    }
    {
        BudgetInputs inputs;
        inputs.advisory = signal(64, "os advisory");
        inputs.safety_reserve = 100;
        expect_error(inputs, "safety_reserve:", "reserve larger than advisory");
    }
    {
        BudgetInputs inputs;
        inputs.configured = signal(200, "engine config");
        inputs.advisory = signal(64, "os advisory");
        inputs.safety_reserve = 32;
        const BudgetResult result = budget_of(inputs);
        check(result.snapshot.effective == 32, "advisory - reserve wins over configured");
    }
}

void test_pressure_step_down_is_monotone() {
    BudgetInputs inputs;
    inputs.configured = signal(100, "engine config");
    BudgetSnapshot current = budget_of(inputs).snapshot;
    check(current.effective == 100, "start");

    BudgetResult step = tighten_for_pressure(current, 25);
    check(step.ok && step.snapshot.effective == 75, "25% step-down");
    check(step.snapshot.pressure_reductions == 1, "pressure counter");
    expect_contains(step.snapshot.formula, "pressure -25% -> 75", "pressure formula");
    check(step.snapshot.effective <= current.effective, "step must not increase");

    current = step.snapshot;
    step = tighten_for_pressure(current, 10);
    check(step.ok && step.snapshot.effective == 68, "second step-down floors (75 - 7 = 68)");
    check(step.snapshot.pressure_reductions == 2, "pressure counter increments");
    check(step.snapshot.effective <= current.effective, "second step must not increase");

    BudgetResult zero = tighten_for_pressure(current, 0);
    check(zero.ok && zero.snapshot.effective == current.effective, "0% changes nothing");
    check(zero.snapshot.pressure_reductions == current.pressure_reductions + 1, "0% still counts");

    BudgetResult full = tighten_for_pressure(current, 100);
    check(full.ok && full.snapshot.effective == 0, "100% drops to zero");

    BudgetResult invalid = tighten_for_pressure(current, 101);
    check(!invalid.ok, "101% must fail");
    check(invalid.error.rfind("percent_reduction:", 0) == 0, "invalid percent error");
}

void test_repeated_computation_is_deterministic() {
    BudgetInputs inputs;
    inputs.configured = signal(512, "engine config");
    inputs.advisory = signal(480, "os advisory");
    inputs.profile = signal(448, "device profile");
    inputs.safety_reserve = 64;

    const BudgetSnapshot first = budget_of(inputs).snapshot;
    const BudgetSnapshot second = budget_of(inputs).snapshot;
    check(first.effective == second.effective && first.formula == second.formula &&
              first.pressure_reductions == second.pressure_reductions,
          "repeated computation must be identical");
}

}  // namespace

int main() {
    try {
        test_worked_example();
        test_single_signals();
        test_missing_signals_are_not_zero_or_unlimited();
        test_invalid_reserve();
        test_pressure_step_down_is_monotone();
        test_repeated_computation_is_deterministic();

        std::cout << "Resource budget test passed: formula worked example, provenance, missing "
                     "signals, invalid reserve, monotone pressure\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
