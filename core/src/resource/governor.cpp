#include "resource/governor.h"

#include <limits>
#include <string>
#include <utility>

namespace edgeflow::resource {
namespace {

std::uint64_t saturating_add(std::uint64_t a, std::uint64_t b) noexcept {
    if (a > std::numeric_limits<std::uint64_t>::max() - b) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return a + b;
}

std::string token_resource_id(std::uint64_t token_id) {
    return "token-" + std::to_string(token_id);
}

}  // namespace

std::string reservation_resource_id(std::uint64_t token_id) {
    return token_resource_id(token_id);
}

const char* admission_outcome_name(AdmissionOutcome outcome) noexcept {
    switch (outcome) {
        case AdmissionOutcome::Admitted:
            return "admitted";
        case AdmissionOutcome::NeedsEviction:
            return "needs_eviction";
        case AdmissionOutcome::Rejected:
        default:
            return "rejected";
    }
}

const char* admission_reason_name(AdmissionReason reason) noexcept {
    switch (reason) {
        case AdmissionReason::None:
            return "none";
        case AdmissionReason::InvalidRequest:
            return "invalid_request";
        case AdmissionReason::Oversize:
            return "oversize";
        case AdmissionReason::DeadlineInfeasible:
            return "deadline_infeasible";
        case AdmissionReason::ClassCapExceeded:
            return "class_cap_exceeded";
        case AdmissionReason::BudgetExhausted:
            return "budget_exhausted";
        case AdmissionReason::BudgetExhaustedNonEvictable:
        default:
            return "budget_exhausted_non_evictable";
    }
}

std::string describe(const AdmissionDecision& decision) {
    std::string text = "decision: ";
    text += admission_outcome_name(decision.outcome);
    text += " (" + std::string(admission_reason_name(decision.reason)) + ")";
    text += ", token: " + std::to_string(decision.token_id);
    text += ", requested: " + std::to_string(decision.requested_bytes);
    text += ", effective: " + std::to_string(decision.effective_bytes);
    text += ", committed: " + std::to_string(decision.committed_bytes);
    text += ", pending: " + std::to_string(decision.pending_bytes);
    if (!decision.detail.empty()) text += "\n  detail: " + decision.detail;
    for (const EvictionRecommendation& recommendation : decision.recommendations) {
        text += "\n  recommend release " + recommendation.id + " (" +
                std::to_string(recommendation.amount.bytes) + " bytes, " +
                amount_kind_name(recommendation.amount.kind) + ", tick " +
                std::to_string(recommendation.last_used_tick) + ")";
    }
    return text;
}

// ---------------------------------------------------------------------------
// ReservationToken
// ---------------------------------------------------------------------------

ReservationToken::ReservationToken(ResourceGovernor* governor, std::uint64_t id,
                                   std::string owner, std::uint64_t bytes) noexcept
    : governor_(governor), token_id_(id), owner_(std::move(owner)), bytes_(bytes), committed_(false) {}

ReservationToken::~ReservationToken() { release(); }

ReservationToken::ReservationToken(ReservationToken&& other) noexcept
    : governor_(other.governor_),
      token_id_(other.token_id_),
      owner_(std::move(other.owner_)),
      bytes_(other.bytes_),
      committed_(other.committed_) {
    other.governor_ = nullptr;
    other.token_id_ = 0;
    other.bytes_ = 0;
    other.committed_ = false;
}

ReservationToken& ReservationToken::operator=(ReservationToken&& other) noexcept {
    if (this == &other) return *this;
    release();
    governor_ = other.governor_;
    token_id_ = other.token_id_;
    owner_ = std::move(other.owner_);
    bytes_ = other.bytes_;
    committed_ = other.committed_;
    other.governor_ = nullptr;
    other.token_id_ = 0;
    other.bytes_ = 0;
    other.committed_ = false;
    return *this;
}

std::string ReservationToken::commit(Amount actual) {
    if (governor_ == nullptr || token_id_ == 0) return "token: empty";
    const std::string error = governor_->commit_reservation(token_id_, actual);
    if (!error.empty()) return error;
    bytes_ = actual.bytes;
    committed_ = true;
    return {};
}

void ReservationToken::release() noexcept {
    try {
        if (governor_ != nullptr && token_id_ != 0) {
            if (committed_) {
                (void)governor_->release_resource(token_resource_id(token_id_));
            } else {
                (void)governor_->release_reservation(token_id_);
            }
        }
    } catch (...) {
        // Destruct must not throw; accounting is still visible via the governor.
    }
    governor_ = nullptr;
    token_id_ = 0;
    bytes_ = 0;
    committed_ = false;
}

// ---------------------------------------------------------------------------
// ResourceGovernor
// ---------------------------------------------------------------------------

ResourceGovernor::ResourceGovernor(BudgetSnapshot budget) : budget_(std::move(budget)) {}

std::string ResourceGovernor::register_resource(const ResourceEntry& entry) {
    std::lock_guard<std::mutex> lock(mutex_);
    return ledger_.register_resource(entry);
}

std::string ResourceGovernor::release_resource(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    return ledger_.release_resource(id);
}

bool ResourceGovernor::set_pinned(const std::string& id, bool pinned) {
    std::lock_guard<std::mutex> lock(mutex_);
    return ledger_.set_pinned(id, pinned);
}

bool ResourceGovernor::touch_resource(const std::string& id, std::uint64_t tick) {
    std::lock_guard<std::mutex> lock(mutex_);
    return ledger_.touch(id, tick);
}

AccountingSnapshot ResourceGovernor::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    AccountingSnapshot snapshot = ledger_.snapshot();
    snapshot.pending = pending_bytes_locked();
    return snapshot;
}

BudgetSnapshot ResourceGovernor::budget() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return budget_;
}

std::string ResourceGovernor::apply_pressure(unsigned percent_reduction) {
    std::lock_guard<std::mutex> lock(mutex_);
    BudgetResult tightened = tighten_for_pressure(budget_, percent_reduction);
    if (!tightened.ok) return tightened.error;
    if (tightened.snapshot.effective > budget_.effective) {
        return "pressure: effective budget must not increase";
    }
    budget_ = tightened.snapshot;
    return {};
}

std::uint64_t ResourceGovernor::pending_bytes_locked() const {
    std::uint64_t total = 0;
    for (const auto& item : pending_) {
        total = saturating_add(total, item.second.amount.bytes);
    }
    return total;
}

std::uint64_t ResourceGovernor::used_locked() const {
    return saturating_add(ledger_.snapshot().committed, pending_bytes_locked());
}

bool ResourceGovernor::fits_locked(std::uint64_t used, std::uint64_t bytes) const {
    if (bytes > budget_.effective) return false;
    if (used > budget_.effective - bytes) return false;
    return true;
}

std::uint64_t ResourceGovernor::class_usage_locked(const std::string& resource_class) const {
    std::uint64_t total = 0;
    for (const ResourceEntry& entry : ledger_.counted_entries()) {
        if (entry.resource_class == resource_class) {
            total = saturating_add(total, entry.amount.bytes);
        }
    }
    for (const auto& item : pending_) {
        if (item.second.resource_class == resource_class) {
            total = saturating_add(total, item.second.amount.bytes);
        }
    }
    return total;
}

std::string ResourceGovernor::class_cap_error_locked(const ReservationRequest& request,
                                                     std::uint64_t extra_bytes) const {
    if (request.resource_class.empty()) return {};
    const auto cap = class_caps_.find(request.resource_class);
    if (cap == class_caps_.end()) return {};
    const std::uint64_t needed = saturating_add(request.amount.bytes, extra_bytes);
    const std::uint64_t usage = class_usage_locked(request.resource_class);
    if (needed > cap->second || usage > cap->second - needed) {
        return "class_cap: request exceeds class cap for " + request.resource_class;
    }
    return {};
}

std::vector<EvictionCandidate> ResourceGovernor::eviction_candidates_locked() const {
    std::vector<EvictionCandidate> candidates;
    for (const ResourceEntry& entry : ledger_.counted_entries()) {
        EvictionCandidate candidate;
        candidate.id = entry.id;
        candidate.identity = entry.identity;
        candidate.amount = entry.amount;
        candidate.last_used_tick = entry.last_used_tick;
        candidate.pinned = entry.pinned;
        candidates.push_back(std::move(candidate));
    }
    return candidates;
}

ReservationResult ResourceGovernor::reserve(const ReservationRequest& request) {
    std::lock_guard<std::mutex> lock(mutex_);
    ReservationResult result;
    if (request.owner.empty()) {
        result.error = "owner: required";
        return result;
    }
    if (request.amount.bytes == 0) {
        result.error = "amount: bytes must be positive";
        return result;
    }
    const std::string cap_error = class_cap_error_locked(request, 0);
    if (!cap_error.empty()) {
        result.error = cap_error;
        return result;
    }
    if (!fits_locked(used_locked(), request.amount.bytes)) {
        result.error = "budget: request exceeds available accounting capacity";
        return result;
    }

    const std::uint64_t id = next_token_++;
    OutstandingReservation outstanding;
    outstanding.token_id = id;
    outstanding.owner = request.owner;
    outstanding.category = request.category;
    outstanding.amount = request.amount;
    outstanding.resource_class = request.resource_class;
    outstanding.sharing_key = request.sharing_key;
    pending_.emplace(id, std::move(outstanding));

    result.ok = true;
    result.token_id = id;
    result.bytes = request.amount.bytes;
    return result;
}

std::string ResourceGovernor::commit_reservation(std::uint64_t token_id, Amount actual) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = pending_.find(token_id);
    if (found == pending_.end()) return "reservation: unknown token";
    if (actual.bytes == 0) return "amount: bytes must be positive";
    if (actual.bytes > found->second.amount.bytes) {
        return "reservation: actual exceeds reserved; request a growth reservation";
    }

    const OutstandingReservation reservation = found->second;
    ResourceEntry entry;
    entry.id = token_resource_id(token_id);
    entry.identity = reservation.owner;
    entry.category = reservation.category;
    entry.amount = actual;
    entry.sharing_key = reservation.sharing_key;
    entry.owner = reservation.owner;
    entry.resource_class = reservation.resource_class;

    pending_.erase(found);  // unused capacity above `actual` is returned immediately
    const std::string error = ledger_.register_resource(entry);
    if (!error.empty()) {
        pending_.emplace(token_id, reservation);
        return "commit: " + error;
    }
    return {};
}

std::string ResourceGovernor::grow_reservation(std::uint64_t token_id, Amount new_amount) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = pending_.find(token_id);
    if (found == pending_.end()) return "reservation: unknown token";
    if (new_amount.bytes == 0) return "amount: bytes must be positive";
    if (new_amount.bytes <= found->second.amount.bytes) {
        return "reservation: growth amount must exceed the current reservation";
    }

    const std::uint64_t delta = new_amount.bytes - found->second.amount.bytes;
    ReservationRequest probe;
    probe.resource_class = found->second.resource_class;
    probe.amount = found->second.amount;
    const std::string cap_error = class_cap_error_locked(probe, delta);
    if (!cap_error.empty()) return cap_error;
    if (!fits_locked(used_locked(), delta)) {
        return "budget: growth exceeds available accounting capacity";
    }

    found->second.amount = new_amount;
    return {};
}

std::string ResourceGovernor::release_reservation(std::uint64_t token_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = pending_.find(token_id);
    if (found == pending_.end()) return "reservation: unknown token";
    pending_.erase(found);
    return {};
}

std::vector<OutstandingReservation> ResourceGovernor::outstanding_reservations() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<OutstandingReservation> result;
    result.reserve(pending_.size());
    for (const auto& item : pending_) result.push_back(item.second);
    return result;
}

AdmissionDecision ResourceGovernor::admit(const AdmissionRequest& request) {
    std::lock_guard<std::mutex> lock(mutex_);

    const ReservationRequest& reservation = request.reservation;
    AdmissionDecision decision;
    const std::uint64_t committed = ledger_.snapshot().committed;
    const std::uint64_t pending = pending_bytes_locked();
    const std::uint64_t used = saturating_add(committed, pending);
    decision.requested_bytes = reservation.amount.bytes;
    decision.effective_bytes = budget_.effective;
    decision.committed_bytes = committed;
    decision.pending_bytes = pending;

    // 1. invalid request
    if (reservation.owner.empty() || reservation.amount.bytes == 0) {
        decision.outcome = AdmissionOutcome::Rejected;
        decision.reason = AdmissionReason::InvalidRequest;
        decision.detail = reservation.owner.empty() ? "owner: required" : "amount: bytes must be positive";
        return decision;
    }

    // 2. oversize
    if (reservation.amount.bytes > budget_.effective) {
        decision.outcome = AdmissionOutcome::Rejected;
        decision.reason = AdmissionReason::Oversize;
        decision.detail = "requested " + std::to_string(reservation.amount.bytes) +
                          " bytes exceeds the effective budget " +
                          std::to_string(budget_.effective);
        return decision;
    }

    // 3. deadline feasibility: only a trustworthy Infeasible rejects; Unknown is
    //    ignored because scheduling is W6's responsibility (ADR-0009 D11).
    if (request.deadline.state == DeadlineFeasibility::State::Infeasible) {
        decision.outcome = AdmissionOutcome::Rejected;
        decision.reason = AdmissionReason::DeadlineInfeasible;
        decision.detail = request.deadline.source.empty()
                              ? "deadline feasibility reported infeasible"
                              : "deadline feasibility reported infeasible by " +
                                    request.deadline.source;
        return decision;
    }

    // 4. class cap
    const std::string cap_error = class_cap_error_locked(reservation, 0);
    if (!cap_error.empty()) {
        decision.outcome = AdmissionOutcome::Rejected;
        decision.reason = AdmissionReason::ClassCapExceeded;
        decision.detail = cap_error;
        return decision;
    }

    // 5. fits now: reserve atomically under the same lock
    if (fits_locked(used, reservation.amount.bytes)) {
        const std::uint64_t id = next_token_++;
        OutstandingReservation outstanding;
        outstanding.token_id = id;
        outstanding.owner = reservation.owner;
        outstanding.category = reservation.category;
        outstanding.amount = reservation.amount;
        outstanding.resource_class = reservation.resource_class;
        outstanding.sharing_key = reservation.sharing_key;
        pending_.emplace(id, std::move(outstanding));

        decision.outcome = AdmissionOutcome::Admitted;
        decision.reason = AdmissionReason::None;
        decision.token_id = id;
        decision.detail = "admitted " + std::to_string(reservation.amount.bytes) +
                          " bytes with token " + std::to_string(id);
        return decision;
    }

    // 6. eviction scan: recommendations only, nothing is freed here
    const std::uint64_t total = saturating_add(used, reservation.amount.bytes);
    const std::uint64_t need = total > budget_.effective ? total - budget_.effective : 0;
    const std::vector<EvictionCandidate> candidates = eviction_candidates_locked();
    std::vector<EvictionRecommendation> recommendations =
        resource::recommend_eviction(candidates, need);

    bool any_evictable = false;
    for (const EvictionCandidate& candidate : candidates) {
        if (!candidate.pinned) any_evictable = true;
    }
    std::uint64_t reclaimable = 0;
    for (const EvictionRecommendation& recommendation : recommendations) {
        reclaimable = saturating_add(reclaimable, recommendation.amount.bytes);
    }
    decision.recommendations = std::move(recommendations);

    if (!any_evictable) {
        decision.outcome = AdmissionOutcome::Rejected;
        decision.reason = AdmissionReason::BudgetExhaustedNonEvictable;
        decision.detail = "budget exhausted by non-evictable resources: need " +
                          std::to_string(need) + " more bytes, no unpinned resources";
        return decision;
    }
    if (reclaimable >= need) {
        decision.outcome = AdmissionOutcome::NeedsEviction;
        decision.reason = AdmissionReason::BudgetExhausted;
        decision.detail = "need " + std::to_string(need) +
                          " more bytes; release the recommended resources and retry admission";
        return decision;
    }
    decision.outcome = AdmissionOutcome::Rejected;
    decision.reason = AdmissionReason::BudgetExhausted;
    decision.detail = "budget exhausted: need " + std::to_string(need) +
                      " more bytes, evictable resources cover only " +
                      std::to_string(reclaimable);
    return decision;
}

std::vector<EvictionRecommendation> ResourceGovernor::recommend_eviction(
    std::uint64_t need_bytes) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return resource::recommend_eviction(eviction_candidates_locked(), need_bytes);
}

void ResourceGovernor::set_class_cap(const std::string& resource_class, std::uint64_t bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (resource_class.empty()) return;
    class_caps_[resource_class] = bytes;
}

}  // namespace edgeflow::resource
