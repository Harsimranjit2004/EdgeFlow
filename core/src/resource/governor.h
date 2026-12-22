#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "resource/accounting.h"
#include "resource/budget.h"
#include "resource/eviction.h"

namespace edgeflow::resource {

// W5-A03/A04/A05 — the resource governor (ADR-0009).
//
// One decision authority over the ledger, the budget and the pending
// reservations, guarded by one mutex: concurrent admission cannot double-spend
// the accounting envelope. Accounting bytes are NOT a process RSS cap.

struct ReservationRequest {
    std::string owner;
    ResourceCategory category = ResourceCategory::WorkingSetReservation;
    Amount amount;
    std::string resource_class;  // "" = default uncapped class
    std::string sharing_key;     // kept for the committed ledger entry
};

struct ReservationResult {
    bool ok = false;
    std::string error;  // "<field>: <reason>" when !ok
    std::uint64_t token_id = 0;
    std::uint64_t bytes = 0;
};

struct OutstandingReservation {
    std::uint64_t token_id = 0;
    std::string owner;
    ResourceCategory category = ResourceCategory::WorkingSetReservation;
    Amount amount;
    std::string resource_class;
    std::string sharing_key;
};

struct DeadlineFeasibility {
    enum class State {
        Unknown,
        Feasible,
        Infeasible,
    };
    State state = State::Unknown;
    std::string source;
};

struct AdmissionRequest {
    ReservationRequest reservation;
    DeadlineFeasibility deadline;
};

enum class AdmissionOutcome {
    Admitted,
    Rejected,
    NeedsEviction,
};

enum class AdmissionReason {
    None,
    InvalidRequest,
    Oversize,
    DeadlineInfeasible,
    ClassCapExceeded,
    BudgetExhausted,
    BudgetExhaustedNonEvictable,
};

struct AdmissionDecision {
    AdmissionOutcome outcome = AdmissionOutcome::Rejected;
    AdmissionReason reason = AdmissionReason::None;
    std::string detail;
    std::uint64_t token_id = 0;  // non-zero only when Admitted
    std::uint64_t requested_bytes = 0;
    std::uint64_t effective_bytes = 0;
    std::uint64_t committed_bytes = 0;
    std::uint64_t pending_bytes = 0;
    std::vector<EvictionRecommendation> recommendations;  // advisory, never executed here
};

const char* admission_outcome_name(AdmissionOutcome outcome) noexcept;
const char* admission_reason_name(AdmissionReason reason) noexcept;
std::string describe(const AdmissionDecision& decision);

// Internal stable ledger id created when a reservation token is committed.
std::string reservation_resource_id(std::uint64_t token_id);

class ResourceGovernor;

// Move-only reservation handle: copying would duplicate release rights. The
// explicit verbs are commit() and release(); the destructor calls release() so
// a forgotten token cannot leak accounting silently. The governor must outlive
// the token.
class ReservationToken {
public:
    ReservationToken() = default;
    ReservationToken(ResourceGovernor* governor, std::uint64_t id, std::string owner,
                     std::uint64_t bytes) noexcept;
    ~ReservationToken();

    ReservationToken(const ReservationToken&) = delete;
    ReservationToken& operator=(const ReservationToken&) = delete;
    ReservationToken(ReservationToken&& other) noexcept;
    ReservationToken& operator=(ReservationToken&& other) noexcept;

    explicit operator bool() const noexcept { return governor_ != nullptr && token_id_ != 0; }
    std::uint64_t id() const noexcept { return token_id_; }
    const std::string& owner() const noexcept { return owner_; }
    std::uint64_t bytes() const noexcept { return bytes_; }

    // "" on success or "<field>: <reason>". Clears the token on success.
    std::string commit(Amount actual);
    void release() noexcept;

private:
    ResourceGovernor* governor_ = nullptr;
    std::uint64_t token_id_ = 0;
    std::string owner_;
    std::uint64_t bytes_ = 0;
    bool committed_ = false;
};

class ResourceGovernor {
public:
    explicit ResourceGovernor(BudgetSnapshot budget);

    ResourceGovernor(const ResourceGovernor&) = delete;
    ResourceGovernor& operator=(const ResourceGovernor&) = delete;

    // ---- W5-A01 accounting ----
    std::string register_resource(const ResourceEntry& entry);
    std::string release_resource(const std::string& id);
    bool set_pinned(const std::string& id, bool pinned);
    bool touch_resource(const std::string& id, std::uint64_t tick);
    AccountingSnapshot snapshot() const;
    BudgetSnapshot budget() const;

    // ---- W5-A02 pressure ----
    // Tightens the current budget monotonically (never increases it) and never
    // releases existing accounting; only future admission is affected.
    std::string apply_pressure(unsigned percent_reduction);

    // ---- W5-A03 reservations ----
    ReservationResult reserve(const ReservationRequest& request);
    std::string commit_reservation(std::uint64_t token_id, Amount actual);
    std::string grow_reservation(std::uint64_t token_id, Amount new_amount);
    std::string release_reservation(std::uint64_t token_id);
    std::vector<OutstandingReservation> outstanding_reservations() const;

    // ---- W5-A04/A05 admission and eviction ----
    AdmissionDecision admit(const AdmissionRequest& request);
    std::vector<EvictionRecommendation> recommend_eviction(std::uint64_t need_bytes) const;
    void set_class_cap(const std::string& resource_class, std::uint64_t bytes);

private:
    std::uint64_t pending_bytes_locked() const;
    std::uint64_t used_locked() const;
    std::uint64_t class_usage_locked(const std::string& resource_class) const;
    bool fits_locked(std::uint64_t used, std::uint64_t bytes) const;
    std::string class_cap_error_locked(const ReservationRequest& request,
                                       std::uint64_t extra_bytes) const;
    std::vector<EvictionCandidate> eviction_candidates_locked() const;

    mutable std::mutex mutex_;
    ResourceLedger ledger_;
    BudgetSnapshot budget_;
    std::map<std::uint64_t, OutstandingReservation> pending_;
    std::map<std::string, std::uint64_t> class_caps_;
    std::uint64_t next_token_ = 1;
};

}  // namespace edgeflow::resource
