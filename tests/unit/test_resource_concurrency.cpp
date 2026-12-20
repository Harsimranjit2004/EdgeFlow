// W5-A06 — admission conformance, concurrency and pressure tests (ADR-0009 D13).
//
// Hand-checkable 100-unit fixtures: contention, release/reacquire, churn,
// pressure step-down and pinned exclusion. Run under TSan as well as the normal
// lanes; nothing here claims a physical-device pressure test.
#include "resource/governor.h"

#include <atomic>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace edgeflow::resource;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

BudgetSnapshot budget_with(std::uint64_t effective) {
    BudgetInputs inputs;
    inputs.configured = BudgetSignal{true, effective, "conformance test configured"};
    const BudgetResult result = compute_budget(inputs);
    if (!result.ok) throw std::runtime_error("test budget failed: " + result.error);
    return result.snapshot;
}

ResourceEntry resource(const std::string& id, std::uint64_t bytes, std::uint64_t tick,
                       bool pinned) {
    ResourceEntry entry;
    entry.id = id;
    entry.identity = "conformance-model";
    entry.category = ResourceCategory::EdgeflowBuffer;
    entry.amount = Amount{AmountKind::Exact, bytes};
    entry.owner = "conformance-owner";
    entry.pinned = pinned;
    entry.last_used_tick = tick;
    return entry;
}

AdmissionRequest admission(const std::string& owner, std::uint64_t bytes) {
    AdmissionRequest request;
    request.reservation.owner = owner;
    request.reservation.category = ResourceCategory::EdgeflowBuffer;
    request.reservation.amount = Amount{AmountKind::Exact, bytes};
    return request;
}

// 20 workers each ask for 10 units against a 100-unit budget. Exactly 10 must
// be admitted; every rejection must explain itself and create no token.
void test_contention_admits_exactly_budget_over_amount() {
    ResourceGovernor governor(budget_with(100));
    constexpr int kWorkers = 20;
    std::mutex results_mutex;
    std::vector<std::uint64_t> tokens;
    int admitted = 0;
    int rejected = 0;
    std::atomic<int> bad_rejections{0};

    std::vector<std::thread> threads;
    threads.reserve(kWorkers);
    for (int index = 0; index < kWorkers; ++index) {
        threads.emplace_back([&, index] {
            const AdmissionDecision decision =
                governor.admit(admission("worker-" + std::to_string(index), 10));
            std::lock_guard<std::mutex> lock(results_mutex);
            if (decision.outcome == AdmissionOutcome::Admitted) {
                ++admitted;
                tokens.push_back(decision.token_id);
            } else {
                ++rejected;
                if (decision.token_id != 0 ||
                    decision.outcome != AdmissionOutcome::Rejected ||
                    (decision.reason != AdmissionReason::BudgetExhaustedNonEvictable &&
                     decision.reason != AdmissionReason::BudgetExhausted)) {
                    bad_rejections.fetch_add(1);
                }
            }
        });
    }
    for (std::thread& thread : threads) thread.join();

    check(bad_rejections.load() == 0, "a rejection was missing its reason or created a token");
    check(admitted == 10, "exactly 10 workers of 10 must be admitted against budget 100");
    check(rejected == 10, "the other 10 workers must be rejected");
    check(std::set<std::uint64_t>(tokens.begin(), tokens.end()).size() == 10,
          "admitted tokens must be unique");

    const AccountingSnapshot snapshot = governor.snapshot();
    check(snapshot.committed == 0 && snapshot.pending == 100,
          "final ledger must be exactly pending 100");
    check(snapshot.committed + snapshot.pending <= 100,
          "committed + pending must never exceed the effective budget");
    check(governor.outstanding_reservations().size() == 10, "outstanding tokens");
}

// After five tokens are released, five more reservations must fit while the
// ledger stays at or below 100 throughout.
void test_release_reacquire_stays_bounded() {
    ResourceGovernor governor(budget_with(100));
    std::vector<std::uint64_t> tokens;
    for (int index = 0; index < 10; ++index) {
        const ReservationResult reserved =
            governor.reserve(ReservationRequest{"initial-" + std::to_string(index),
                                                ResourceCategory::EdgeflowBuffer,
                                                Amount{AmountKind::Exact, 10}});
        check(reserved.ok, "initial ten must fit");
        tokens.push_back(reserved.token_id);
        const AccountingSnapshot snapshot = governor.snapshot();
        check(snapshot.pending <= 100, "pending exceeded 100 during initial fill");
    }

    for (int index = 0; index < 5; ++index) {
        check(governor.release_reservation(tokens[static_cast<std::size_t>(index)]).empty(),
              "release one of the first five");
        check(governor.snapshot().pending <= 100, "pending exceeded 100 during release");
    }

    std::atomic<int> reacquired{0};
    std::vector<std::thread> threads;
    for (int index = 0; index < 5; ++index) {
        threads.emplace_back([&, index] {
            const ReservationResult reserved =
                governor.reserve(ReservationRequest{"reacquire-" + std::to_string(index),
                                                    ResourceCategory::EdgeflowBuffer,
                                                    Amount{AmountKind::Exact, 10}});
            if (reserved.ok) reacquired.fetch_add(1);
        });
    }
    for (std::thread& thread : threads) thread.join();

    check(reacquired.load() == 5, "all five released slots must be reacquirable");
    const AccountingSnapshot snapshot = governor.snapshot();
    check(snapshot.pending == 100, "pending must be back at exactly 100");
    check(snapshot.committed + snapshot.pending <= 100, "ledger stayed bounded");

    for (const OutstandingReservation& outstanding : governor.outstanding_reservations()) {
        check(governor.release_reservation(outstanding.token_id).empty(), "release all");
    }
    check(governor.snapshot().pending == 0, "all tokens released");
    check(governor.outstanding_reservations().empty(), "no outstanding tokens");
}

// Concurrent reserve/release churn: every observed snapshot stays within the
// budget and the governor ends balanced.
void test_concurrent_churn_balances() {
    ResourceGovernor governor(budget_with(100));
    constexpr int kThreads = 8;
    constexpr int kIterations = 200;
    std::atomic<bool> violated{false};

    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int worker = 0; worker < kThreads; ++worker) {
        threads.emplace_back([&, worker] {
            for (int iteration = 0; iteration < kIterations; ++iteration) {
                const ReservationResult reserved = governor.reserve(
                    ReservationRequest{"churn-" + std::to_string(worker),
                                       ResourceCategory::EdgeflowBuffer,
                                       Amount{AmountKind::Exact, 10}});
                const AccountingSnapshot snapshot = governor.snapshot();
                if (snapshot.committed + snapshot.pending > 100) violated.store(true);
                if (reserved.ok) {
                    if (!governor.release_reservation(reserved.token_id).empty()) {
                        violated.store(true);
                    }
                }
            }
        });
    }
    for (std::thread& thread : threads) thread.join();

    check(!violated.load(), "an intermediate snapshot exceeded the accounting budget");
    const AccountingSnapshot snapshot = governor.snapshot();
    check(snapshot.pending == 0 && snapshot.committed == 0, "churn must end balanced");
    check(governor.outstanding_reservations().empty(), "churn must leave no outstanding token");
}

void test_pressure_tightens_future_admission_monotonically() {
    ResourceGovernor governor(budget_with(100));
    const AdmissionDecision admitted = governor.admit(admission("s1", 30));
    check(admitted.outcome == AdmissionOutcome::Admitted, "admit 30 before pressure");

    check(governor.apply_pressure(50).empty(), "pressure 50%");
    check(governor.budget().effective == 50, "effective after 50% pressure");
    check(governor.apply_pressure(10).empty(), "pressure 10% more");
    check(governor.budget().effective == 45, "45 <= 50 monotone step-down");
    check(governor.budget().pressure_reductions == 2, "pressure counter");

    // Existing accounting is not released by pressure; admission only tightens.
    check(governor.snapshot().pending == 30, "pressure must not release existing accounting");
    const AdmissionDecision blocked = governor.admit(admission("s2", 30));
    check(blocked.outcome != AdmissionOutcome::Admitted, "30 + 30 > 45 must not admit");
    check(blocked.token_id == 0, "blocked admission must not create a token");

    check(governor.release_reservation(admitted.token_id).empty(), "release the 30");
    const AdmissionDecision retry = governor.admit(admission("s2", 40));
    check(retry.outcome == AdmissionOutcome::Admitted, "40 fits the tightened 45");
    check(governor.release_reservation(retry.token_id).empty(), "release 40");

    check(governor.apply_pressure(100).empty(), "full pressure");
    check(governor.budget().effective == 0, "full pressure drops to zero");
    const AdmissionDecision zero_budget = governor.admit(admission("s3", 1));
    check(zero_budget.outcome == AdmissionOutcome::Rejected &&
              zero_budget.reason == AdmissionReason::Oversize,
          "zero effective budget rejects everything as oversize");

    std::uint64_t previous = governor.budget().effective;
    for (const unsigned percent : {0u, 5u, 10u}) {
        check(governor.apply_pressure(percent).empty(), "additional pressure");
        const std::uint64_t current = governor.budget().effective;
        check(current <= previous, "worsening pressure must never increase the effective budget");
        previous = current;
    }
}

void test_pinned_resources_never_recommended_under_pressure() {
    ResourceGovernor governor(budget_with(100));
    check(governor.register_resource(resource("pinned-weight", 90, 1, true)).empty(),
          "register pinned 90");
    check(governor.register_resource(resource("scratch", 10, 20, false)).empty(),
          "register unpinned 10");
    check(governor.apply_pressure(0).empty(), "no-op pressure");

    const AdmissionDecision first = governor.admit(admission("s1", 15));
    check(first.outcome == AdmissionOutcome::Rejected &&
              first.reason == AdmissionReason::BudgetExhausted,
          "only 10 evictable bytes for a 15-byte need");
    check(first.recommendations.size() == 1 && first.recommendations[0].id == "scratch",
          "only the unpinned resource may be recommended");
    for (const EvictionRecommendation& recommendation : first.recommendations) {
        check(recommendation.id != "pinned-weight", "pinned resource was recommended");
    }

    check(governor.set_pinned("scratch", true), "pin scratch");
    const AdmissionDecision second = governor.admit(admission("s1", 5));
    check(second.outcome == AdmissionOutcome::Rejected &&
              second.reason == AdmissionReason::BudgetExhaustedNonEvictable,
          "all resources pinned must be non-evictable exhaustion");
    check(second.recommendations.empty(), "no recommendations when everything is pinned");
}

}  // namespace

int main() {
    try {
        test_contention_admits_exactly_budget_over_amount();
        test_release_reacquire_stays_bounded();
        test_concurrent_churn_balances();
        test_pressure_tightens_future_admission_monotonically();
        test_pinned_resources_never_recommended_under_pressure();

        std::cout << "Resource concurrency test passed: contention, release/reacquire, churn, "
                     "pressure monotonicity, pinned exclusion\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
