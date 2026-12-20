// W5-A03/A04/A05 — reservation lifecycle, admission policy and eviction tests
// (ADR-0009 D10–D12).
//
// Hand-checkable 100-unit fixtures. Every reservation/decision carries its
// owner; unknown facts are fail-closed; eviction is a recommendation only.
#include "resource/governor.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace edgeflow::resource;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_error(const std::string& error, const std::string& prefix, const char* what) {
    if (error.empty()) throw std::runtime_error(std::string(what) + ": expected an error");
    if (error.rfind(prefix, 0) != 0) {
        throw std::runtime_error(std::string(what) + ": expected error starting \"" + prefix +
                                 "\", got \"" + error + "\"");
    }
}

void expect_contains(const std::string& text, const std::string& needle, const char* what) {
    if (text.find(needle) == std::string::npos) {
        throw std::runtime_error(std::string(what) + ": \"" + needle + "\" not found in:\n" + text);
    }
}

BudgetSnapshot budget_with(std::uint64_t effective) {
    BudgetInputs inputs;
    inputs.configured = BudgetSignal{true, effective, "test configured"};
    const BudgetResult result = compute_budget(inputs);
    if (!result.ok) throw std::runtime_error("test budget failed: " + result.error);
    return result.snapshot;
}

ResourceEntry resource(const std::string& id, std::uint64_t bytes, std::uint64_t tick,
                       bool pinned = false,
                       ResourceCategory category = ResourceCategory::EdgeflowBuffer,
                       AmountKind kind = AmountKind::Exact) {
    ResourceEntry entry;
    entry.id = id;
    entry.identity = "model-under-test";
    entry.category = category;
    entry.amount = Amount{kind, bytes};
    entry.owner = "session-owner";
    entry.pinned = pinned;
    entry.last_used_tick = tick;
    return entry;
}

ReservationRequest reservation(const std::string& owner, std::uint64_t bytes,
                               ResourceCategory category = ResourceCategory::EdgeflowBuffer,
                               const std::string& resource_class = "") {
    ReservationRequest request;
    request.owner = owner;
    request.category = category;
    request.amount = Amount{AmountKind::Exact, bytes};
    request.resource_class = resource_class;
    return request;
}

AdmissionRequest admission(const std::string& owner, std::uint64_t bytes,
                           const std::string& resource_class = "") {
    AdmissionRequest request;
    request.reservation = reservation(owner, bytes, ResourceCategory::EdgeflowBuffer,
                                      resource_class);
    return request;
}

// ---------------------------------------------------------------------------
// A03 — reservation lifecycle
// ---------------------------------------------------------------------------

void test_reserve_balances_with_budget() {
    // Worked example: budget 100, committed 60, pending 20; a 25-unit request
    // is rejected because 60 + 20 + 25 > 100. Releasing the 20 lets it in.
    ResourceGovernor governor(budget_with(100));
    check(governor.register_resource(resource("committed-1", 60, 1)).empty(), "register 60");

    const ReservationResult first = governor.reserve(reservation("s1", 20));
    check(first.ok && first.token_id != 0 && first.bytes == 20, "reserve 20");
    check(governor.snapshot().pending == 20, "pending after first reserve");
    check(governor.outstanding_reservations().size() == 1, "outstanding token count");
    check(governor.outstanding_reservations()[0].owner == "s1", "token owner");

    const ReservationResult over = governor.reserve(reservation("s2", 25));
    check(!over.ok, "60 + 20 + 25 > 100 must be rejected");
    expect_error(over.error, "budget:", "overcommit error");

    check(governor.release_reservation(first.token_id).empty(), "release reservation");
    const ReservationResult retry = governor.reserve(reservation("s2", 25));
    check(retry.ok && retry.bytes == 25, "25 fits after releasing 20");
    check(governor.snapshot().pending == 25, "pending after retry");
    check(governor.snapshot().committed == 60, "committed unchanged by reservations");
}

void test_reservation_validation_and_duplicate_release() {
    ResourceGovernor governor(budget_with(100));
    expect_error(governor.reserve(reservation("", 10)).error, "owner:", "empty owner");
    expect_error(governor.reserve(reservation("s1", 0)).error, "amount:", "zero bytes");

    const ReservationResult result = governor.reserve(reservation("s1", 10));
    check(result.ok, "reserve");
    check(governor.release_reservation(result.token_id).empty(), "release once");
    expect_error(governor.release_reservation(result.token_id), "reservation:",
                 "duplicate release");
    expect_error(governor.release_reservation(9999), "reservation:", "unknown token");
    check(governor.snapshot().pending == 0, "pending after release");
}

void test_commit_and_growth() {
    {
        ResourceGovernor governor(budget_with(100));
        const ReservationResult reserved = governor.reserve(reservation("s1", 20));
        check(reserved.ok, "reserve 20");

        // Actual growth beyond the estimate needs an explicit growth reservation.
        expect_error(governor.commit_reservation(reserved.token_id, Amount{AmountKind::Exact, 25}),
                     "reservation:", "actual exceeds reserved");
        check(governor.snapshot().pending == 20, "failed commit must keep the reservation");

        check(governor.commit_reservation(reserved.token_id, Amount{AmountKind::Exact, 15}).empty(),
              "commit with actual 15");
        AccountingSnapshot snapshot = governor.snapshot();
        check(snapshot.pending == 0, "commit clears pending");
        check(snapshot.committed == 15, "commit counts actual bytes");
        check(governor.release_resource("token-1").empty(), "released committed resource");
        expect_error(governor.release_resource("token-1"), "id:", "duplicate committed release");
        check(governor.snapshot().committed == 0, "committed after release");
        expect_error(governor.commit_reservation(reserved.token_id, Amount{AmountKind::Exact, 5}),
                     "reservation:", "commit after release");
    }
    {
        ResourceGovernor governor(budget_with(100));
        check(governor.register_resource(resource("committed-1", 60, 1)).empty(), "register 60");
        const ReservationResult reserved = governor.reserve(reservation("s1", 10));
        check(reserved.ok, "reserve 10");
        expect_error(governor.grow_reservation(reserved.token_id, Amount{AmountKind::Exact, 5}),
                     "reservation:", "growth must exceed the current reservation");
        expect_error(governor.grow_reservation(reserved.token_id, Amount{AmountKind::Unknown, 0}),
                     "amount:", "zero growth");
        check(governor.grow_reservation(reserved.token_id, Amount{AmountKind::Exact, 20}).empty(),
              "grow to 20");
        check(governor.snapshot().pending == 20, "pending after growth");
        expect_error(governor.grow_reservation(reserved.token_id, Amount{AmountKind::Exact, 45}),
                     "budget:", "growth beyond capacity");
        check(governor.snapshot().pending == 20, "failed growth left pending unchanged");
        expect_error(governor.grow_reservation(9999, Amount{AmountKind::Exact, 50}), "reservation:",
                     "growth on unknown token");
    }
}

void test_reservation_token_is_move_only_raii() {
    ResourceGovernor governor(budget_with(100));
    const ReservationResult reserved = governor.reserve(reservation("s1", 30));
    check(reserved.ok, "reserve 30");

    {
        ReservationToken token(&governor, reserved.token_id, "s1", reserved.bytes);
        check(static_cast<bool>(token), "token is valid");
        check(token.id() == reserved.token_id && token.owner() == "s1" && token.bytes() == 30,
              "token fields");
        ReservationToken moved = std::move(token);
        check(!static_cast<bool>(token), "moved-from token must be empty");
        check(static_cast<bool>(moved), "moved-to token is valid");

        check(moved.commit(Amount{AmountKind::Exact, 20}).empty(), "commit via token");
        check(governor.snapshot().committed == 20 && governor.snapshot().pending == 0,
              "token commit accounting");
        check(moved.bytes() == 20, "token records the committed bytes");
    }
    check(governor.snapshot().committed == 0 && governor.snapshot().pending == 0,
          "token destructor released the committed resource");
}

void test_token_release_cancels_pending() {
    ResourceGovernor governor(budget_with(100));
    const ReservationResult reserved = governor.reserve(reservation("s1", 30));
    {
        ReservationToken token(&governor, reserved.token_id, "s1", reserved.bytes);
        token.release();
        token.release();  // second release is a no-op, never double-frees accounting
        check(governor.snapshot().pending == 0, "token release returns pending capacity");
        check(governor.outstanding_reservations().empty(), "token cleared from outstanding");
    }
    check(governor.snapshot().pending == 0, "destructor after release is harmless");
}

// ---------------------------------------------------------------------------
// A04 — admission policy
// ---------------------------------------------------------------------------

void test_admission_basic_predicates() {
    {
        ResourceGovernor governor(budget_with(100));
        const AdmissionDecision decision = governor.admit(admission("s1", 30));
        check(decision.outcome == AdmissionOutcome::Admitted, "30 <= 100 must be admitted");
        check(decision.reason == AdmissionReason::None, "no reason on admission");
        check(decision.token_id != 0, "admitted decision must carry a token");
        check(decision.requested_bytes == 30 && decision.effective_bytes == 100, "decision bytes");
        check(decision.committed_bytes == 0 && decision.pending_bytes == 0, "pre-decision totals");
        check(governor.snapshot().pending == 30, "pending after admission");
        check(governor.outstanding_reservations().size() == 1, "token created atomically");
        expect_contains(describe(decision), "decision: admitted (none)", "describe admitted");
    }
    {
        ResourceGovernor governor(budget_with(100));
        const AdmissionDecision no_owner = governor.admit(admission("", 10));
        check(no_owner.outcome == AdmissionOutcome::Rejected &&
                  no_owner.reason == AdmissionReason::InvalidRequest,
              "empty owner must be InvalidRequest");
        check(no_owner.token_id == 0, "invalid request must not create a token");
        expect_contains(no_owner.detail, "owner:", "invalid owner detail");

        const AdmissionDecision zero = governor.admit(admission("s1", 0));
        check(zero.reason == AdmissionReason::InvalidRequest, "zero bytes must be InvalidRequest");
        check(governor.snapshot().pending == 0 && governor.outstanding_reservations().empty(),
              "rejected requests must not reserve");
    }
    {
        ResourceGovernor governor(budget_with(100));
        const AdmissionDecision oversize = governor.admit(admission("s1", 150));
        check(oversize.outcome == AdmissionOutcome::Rejected &&
                  oversize.reason == AdmissionReason::Oversize,
              "request larger than effective budget must be Oversize");
        check(oversize.token_id == 0, "oversize must not create a token");
        expect_contains(oversize.detail, "exceeds the effective budget 100", "oversize detail");
    }
}

void test_admission_deadline_feasibility() {
    ResourceGovernor governor(budget_with(100));
    AdmissionRequest infeasible = admission("s1", 10);
    infeasible.deadline.state = DeadlineFeasibility::State::Infeasible;
    infeasible.deadline.source = "w6 scheduler";
    const AdmissionDecision rejected = governor.admit(infeasible);
    check(rejected.outcome == AdmissionOutcome::Rejected &&
              rejected.reason == AdmissionReason::DeadlineInfeasible,
          "trustworthy infeasible deadline must reject");
    check(rejected.token_id == 0, "deadline rejection must not create a token");
    expect_contains(rejected.detail, "w6 scheduler", "deadline detail names the source");

    AdmissionRequest unknown = admission("s1", 10);
    unknown.deadline.state = DeadlineFeasibility::State::Unknown;
    const AdmissionDecision unknown_decision = governor.admit(unknown);
    check(unknown_decision.outcome == AdmissionOutcome::Admitted,
          "Unknown deadline feasibility is ignored (scheduling is W6's job)");

    AdmissionRequest feasible = admission("s2", 10);
    feasible.deadline.state = DeadlineFeasibility::State::Feasible;
    check(governor.admit(feasible).outcome == AdmissionOutcome::Admitted, "Feasible must admit");
}

void test_admission_class_cap() {
    ResourceGovernor governor(budget_with(100));
    governor.set_class_cap("weights", 50);

    const AdmissionDecision too_big = governor.admit(admission("s1", 60, "weights"));
    check(too_big.outcome == AdmissionOutcome::Rejected &&
              too_big.reason == AdmissionReason::ClassCapExceeded,
          "60 > class cap 50 must be ClassCapExceeded");
    check(too_big.token_id == 0, "class cap rejection must not create a token");

    check(governor.admit(admission("s1", 40, "weights")).outcome == AdmissionOutcome::Admitted,
          "40 fits the class cap");
    check(governor.admit(admission("s1", 20, "weights")).reason ==
              AdmissionReason::ClassCapExceeded,
          "40 + 20 > class cap 50");

    // The default (uncapped) class is not limited by the named class cap.
    check(governor.admit(admission("s1", 60)).outcome == AdmissionOutcome::Admitted,
          "default class fits the global budget");
}

void test_admission_eviction_flow_worked_example() {
    // Budget 100, committed 55, pending 20, request 30: oversize passes, fits
    // fails (used 75 + 30 > 100), a safe 55-byte resource can cover the need.
    ResourceGovernor governor(budget_with(100));
    check(governor.register_resource(resource("buf-a", 55, 1)).empty(), "register 55");
    const ReservationResult pending = governor.reserve(reservation("s0", 20));
    check(pending.ok, "reserve 20");

    const AdmissionDecision first = governor.admit(admission("s1", 30));
    check(first.outcome == AdmissionOutcome::NeedsEviction, "must recommend eviction first");
    check(first.reason == AdmissionReason::BudgetExhausted, "needs-eviction reason");
    check(first.token_id == 0, "needs-eviction must not create a token");
    check(first.recommendations.size() == 1, "one candidate recommended");
    check(first.recommendations[0].id == "buf-a", "recommended the safe resource");
    check(first.recommendations[0].amount.bytes == 55, "recommendation size");
    check(governor.snapshot().committed == 55 && governor.snapshot().pending == 20,
          "nothing may be released inside admission");
    expect_contains(describe(first), "recommend release buf-a", "describe recommendation");

    // Retrying without releasing anything must not admit from a stale decision.
    const AdmissionDecision stale = governor.admit(admission("s1", 30));
    check(stale.outcome == AdmissionOutcome::NeedsEviction, "stale retry must not admit");
    check(governor.snapshot().pending == 20, "stale retry must not reserve");

    // The owner releases outside the governor and reports the release.
    check(governor.release_resource("buf-a").empty(), "owner releases buf-a");
    const AdmissionDecision retry = governor.admit(admission("s1", 30));
    check(retry.outcome == AdmissionOutcome::Admitted && retry.token_id != 0,
          "retry after release must admit");
    check(governor.snapshot().pending == 50 && governor.snapshot().committed == 0,
          "final ledger 20 + 30 pending");
}

void test_admission_pinned_only_and_insufficient_evictable() {
    {
        ResourceGovernor governor(budget_with(100));
        check(governor.register_resource(resource("pinned-1", 90, 1, true)).empty(),
              "register pinned 90");
        const AdmissionDecision decision = governor.admit(admission("s1", 20));
        check(decision.outcome == AdmissionOutcome::Rejected &&
                  decision.reason == AdmissionReason::BudgetExhaustedNonEvictable,
              "pinned-only budget must be non-evictable exhaustion");
        check(decision.recommendations.empty(), "pinned resources must never be recommended");
        check(decision.token_id == 0, "rejection must not create a token");
        expect_contains(decision.detail, "no unpinned resources", "non-evictable detail");
    }
    {
        ResourceGovernor governor(budget_with(100));
        check(governor.register_resource(resource("p1", 90, 1, true)).empty(), "pinned 90");
        check(governor.register_resource(resource("u1", 10, 5, false)).empty(), "unpinned 10");
        const AdmissionDecision decision = governor.admit(admission("s1", 20));
        check(decision.outcome == AdmissionOutcome::Rejected &&
                  decision.reason == AdmissionReason::BudgetExhausted,
              "insufficient evictable resources must reject");
        check(decision.recommendations.size() == 1 && decision.recommendations[0].id == "u1",
              "only the unpinned resource is recommended");
        expect_contains(decision.detail, "cover only 10", "insufficient detail");
    }
}

// ---------------------------------------------------------------------------
// A05 — eviction recommendations and safe release
// ---------------------------------------------------------------------------

void test_eviction_ordering_pure_function() {
    // A unpinned tick 5 size 40; B pinned tick 1 size 30; C unpinned tick 2
    // size 50; D unpinned tick 2 size 60; E unpinned tick 2 size 50.
    const std::vector<EvictionCandidate> candidates = {
        {"A", "model-a", Amount{AmountKind::Exact, 40}, 5, false},
        {"B", "model-b", Amount{AmountKind::Exact, 30}, 1, true},
        {"C", "model-c", Amount{AmountKind::Exact, 50}, 2, false},
        {"D", "model-d", Amount{AmountKind::Exact, 60}, 2, false},
        {"E", "model-e", Amount{AmountKind::Exact, 50}, 2, false},
    };

    auto ids = [&](std::uint64_t need) {
        std::vector<std::string> result;
        for (const EvictionRecommendation& item : recommend_eviction(candidates, need)) {
            result.push_back(item.id);
        }
        return result;
    };

    check(ids(0).empty(), "no need means no recommendation");
    check(ids(60) == std::vector<std::string>{"D"}, "size tie-break inside equal tick");
    check(ids(110) == (std::vector<std::string>{"D", "C"}),
          "LRU order: tick 2 group, size then id");
    check(ids(120) == (std::vector<std::string>{"D", "C", "E"}), "id tie-break at equal tick/size");
    check(ids(500) == (std::vector<std::string>{"D", "C", "E", "A"}),
          "all evictable resources when the need cannot be covered");
    for (const std::string& id : ids(500)) {
        check(id != "B", "pinned resource must never be recommended");
    }
}

void test_governor_recommendations_are_advisory() {
    ResourceGovernor governor(budget_with(1000));
    check(governor.register_resource(resource("A", 40, 5)).empty(), "A");
    check(governor.register_resource(resource("B", 30, 1, true)).empty(), "B pinned");
    check(governor.register_resource(resource("C", 50, 2)).empty(), "C");
    check(governor.register_resource(resource("D", 60, 2)).empty(), "D");

    std::vector<EvictionRecommendation> recommendation = governor.recommend_eviction(110);
    check(recommendation.size() == 2 && recommendation[0].id == "D" && recommendation[1].id == "C",
          "governor ordering");
    check(governor.snapshot().committed == 180,
          "recommendation must not change accounting");

    // A candidate that becomes pinned between recommendation and cleanup is
    // excluded on the next call (owner revalidates; governor recomputes).
    check(governor.set_pinned("D", true), "pin D");
    recommendation = governor.recommend_eviction(60);
    check(recommendation.size() == 2 && recommendation[0].id == "C" && recommendation[1].id == "A",
          "pinned D must drop out; C (50) + A (40) covers 60");

    // Touching E changes LRU order for future recommendations.
    check(governor.register_resource(resource("E", 50, 2)).empty(), "E");
    check(governor.touch_resource("E", 1), "touch E to tick 1");
    recommendation = governor.recommend_eviction(110);
    check(recommendation.size() == 3 && recommendation[0].id == "E" &&
              recommendation[1].id == "C" && recommendation[2].id == "A",
          "LRU order must follow the updated tick");

    // Accounting decreases only on confirmed release, exactly once.
    check(governor.release_resource("C").empty(), "confirmed release C");
    check(governor.snapshot().committed == 180,
          "committed after confirmed release (230 - 50 = 180)");
    expect_error(governor.release_resource("C"), "id:", "duplicate release of C");
    check(governor.snapshot().committed == 180, "duplicate release must change nothing");
}

}  // namespace

int main() {
    try {
        test_reserve_balances_with_budget();
        test_reservation_validation_and_duplicate_release();
        test_commit_and_growth();
        test_reservation_token_is_move_only_raii();
        test_token_release_cancels_pending();
        test_admission_basic_predicates();
        test_admission_deadline_feasibility();
        test_admission_class_cap();
        test_admission_eviction_flow_worked_example();
        test_admission_pinned_only_and_insufficient_evictable();
        test_eviction_ordering_pure_function();
        test_governor_recommendations_are_advisory();

        std::cout << "Resource governor test passed: reservations, growth, token RAII, admission "
                     "predicates, eviction ordering, safe release\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
