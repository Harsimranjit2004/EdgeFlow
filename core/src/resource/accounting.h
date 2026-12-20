#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace edgeflow::resource {

// W5-A01 — resource accounting vocabulary (ADR-0009).
//
// Units are accounting bytes. Amounts are tri-state: Exact measured bytes,
// Estimated bytes (a tagged estimate), or Unknown with a conservative byte
// bound. Unknown is never treated as zero and kinds are never merged silently.
// EdgeFlow accounting bytes are not a process RSS measurement (see ADR-0009).

enum class ResourceCategory {
    SharedWeights = 0,        // weights shared across sessions by artifact identity
    SessionPrivateState = 1,  // per-session private state / workspace
    RuntimeOverhead = 2,      // runtime or framework overhead attributable to a load
    WorkingSetReservation = 3,  // capacity reserved before growth
    EdgeflowBuffer = 4,       // EdgeFlow-owned buffers / intermediates
    Unobservable = 5,         // allocations the SDK cannot observe (counted as Unknown)
};

constexpr std::size_t kResourceCategoryCount = 6;

enum class AmountKind {
    Exact,
    Estimated,
    Unknown,
};

struct Amount {
    AmountKind kind = AmountKind::Unknown;
    std::uint64_t bytes = 0;
};

// One accounted registration. `id` is the unique registration key; `sharing_key`
// (SharedWeights only) deduplicates shared blobs by approved artifact identity;
// `pinned` marks active leases / in-flight buffers that must never be evicted.
struct ResourceEntry {
    std::string id;
    std::string identity;
    ResourceCategory category = ResourceCategory::Unobservable;
    Amount amount;
    std::string sharing_key;
    bool pinned = false;
    std::uint64_t last_used_tick = 0;  // monotonic logical tick for LRU ordering
    std::string owner;
    std::string resource_class;        // "" = default uncapped class
};

struct CategoryTotals {
    std::uint64_t exact = 0;
    std::uint64_t estimated = 0;
    std::uint64_t unknown = 0;

    std::uint64_t total() const noexcept { return exact + estimated + unknown; }
};

struct AccountingSnapshot {
    CategoryTotals by_category[kResourceCategoryCount];
    std::uint64_t committed = 0;  // bytes counted once across all active entries
    std::uint64_t pending = 0;    // active reservations not yet committed
    std::uint64_t unknown_bytes = 0;
    std::size_t active_resources = 0;
};

const char* resource_category_name(ResourceCategory category) noexcept;
const char* amount_kind_name(AmountKind kind) noexcept;

// The single accounting ledger. Not thread-safe by itself: the governor owns it
// under its mutex (ADR-0009 D7). Operations return "" on success and
// "<field>: <reason>" on error without changing state.
class ResourceLedger {
public:
    std::string register_resource(const ResourceEntry& entry);
    std::string release_resource(const std::string& id);

    // Entries whose bytes count once (shared duplicates are excluded).
    std::vector<ResourceEntry> counted_entries() const;
    std::vector<ResourceEntry> active_entries() const;
    bool contains(const std::string& id) const;

    // Eviction ordering / pin state updates. Return false for unknown ids.
    bool set_pinned(const std::string& id, bool pinned);
    bool touch(const std::string& id, std::uint64_t tick);

    AccountingSnapshot snapshot() const;

private:
    // Ordered by id for deterministic iteration and snapshot arithmetic.
    std::map<std::string, ResourceEntry> entries_;
    // sharing_key -> member ids in registration order; front() is the counted one.
    std::map<std::string, std::vector<std::string>> shared_members_;
};

std::string describe(const AccountingSnapshot& snapshot);

}  // namespace edgeflow::resource
