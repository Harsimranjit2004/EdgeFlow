#include "resource/accounting.h"

#include <algorithm>
#include <limits>
#include <map>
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

bool is_shared_keyed(const ResourceEntry& entry) noexcept {
    return entry.category == ResourceCategory::SharedWeights && !entry.sharing_key.empty();
}

}  // namespace

const char* resource_category_name(ResourceCategory category) noexcept {
    switch (category) {
        case ResourceCategory::SharedWeights:
            return "shared_weights";
        case ResourceCategory::SessionPrivateState:
            return "session_private_state";
        case ResourceCategory::RuntimeOverhead:
            return "runtime_overhead";
        case ResourceCategory::WorkingSetReservation:
            return "working_set_reservation";
        case ResourceCategory::EdgeflowBuffer:
            return "edgeflow_buffer";
        case ResourceCategory::Unobservable:
        default:
            return "unobservable";
    }
}

const char* amount_kind_name(AmountKind kind) noexcept {
    switch (kind) {
        case AmountKind::Exact:
            return "exact";
        case AmountKind::Estimated:
            return "estimated";
        case AmountKind::Unknown:
        default:
            return "unknown";
    }
}

std::string ResourceLedger::register_resource(const ResourceEntry& entry) {
    if (entry.id.empty()) return "id: required";
    if (entries_.find(entry.id) != entries_.end()) return "id: already registered";
    if (entry.owner.empty()) return "owner: required";
    if (entry.amount.bytes == 0) return "amount: bytes must be positive";

    entries_.emplace(entry.id, entry);
    if (is_shared_keyed(entry)) {
        shared_members_[entry.sharing_key].push_back(entry.id);
    }
    return {};
}

std::string ResourceLedger::release_resource(const std::string& id) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return "id: unknown or already released";

    if (is_shared_keyed(found->second)) {
        const auto group = shared_members_.find(found->second.sharing_key);
        if (group != shared_members_.end()) {
            auto& members = group->second;
            members.erase(std::remove(members.begin(), members.end(), id), members.end());
            if (members.empty()) shared_members_.erase(group);
        }
    }
    entries_.erase(found);
    return {};
}

std::vector<ResourceEntry> ResourceLedger::counted_entries() const {
    std::vector<ResourceEntry> result;
    result.reserve(entries_.size());
    for (const auto& item : entries_) {
        const ResourceEntry& entry = item.second;
        if (is_shared_keyed(entry)) {
            const auto group = shared_members_.find(entry.sharing_key);
            if (group != shared_members_.end() && !group->second.empty() &&
                group->second.front() != entry.id) {
                continue;  // duplicate registration: bytes counted via the representative
            }
        }
        result.push_back(entry);
    }
    return result;
}

std::vector<ResourceEntry> ResourceLedger::active_entries() const {
    std::vector<ResourceEntry> result;
    result.reserve(entries_.size());
    for (const auto& item : entries_) result.push_back(item.second);
    return result;
}

bool ResourceLedger::contains(const std::string& id) const {
    return entries_.find(id) != entries_.end();
}

bool ResourceLedger::set_pinned(const std::string& id, bool pinned) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return false;
    found->second.pinned = pinned;
    return true;
}

bool ResourceLedger::touch(const std::string& id, std::uint64_t tick) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return false;
    found->second.last_used_tick = tick;
    return true;
}

AccountingSnapshot ResourceLedger::snapshot() const {
    AccountingSnapshot snapshot;
    snapshot.active_resources = entries_.size();
    for (const ResourceEntry& entry : counted_entries()) {
        CategoryTotals& totals = snapshot.by_category[static_cast<std::size_t>(entry.category)];
        std::uint64_t* bucket = nullptr;
        switch (entry.amount.kind) {
            case AmountKind::Exact:
                bucket = &totals.exact;
                break;
            case AmountKind::Estimated:
                bucket = &totals.estimated;
                break;
            case AmountKind::Unknown:
            default:
                bucket = &totals.unknown;
                snapshot.unknown_bytes = saturating_add(snapshot.unknown_bytes, entry.amount.bytes);
                break;
        }
        *bucket = saturating_add(*bucket, entry.amount.bytes);
        snapshot.committed = saturating_add(snapshot.committed, entry.amount.bytes);
    }
    return snapshot;
}

std::string describe(const AccountingSnapshot& snapshot) {
    std::string text = "committed: " + std::to_string(snapshot.committed) +
                       ", pending: " + std::to_string(snapshot.pending) +
                       ", unknown: " + std::to_string(snapshot.unknown_bytes) +
                       ", active resources: " + std::to_string(snapshot.active_resources);
    for (std::size_t index = 0; index < kResourceCategoryCount; ++index) {
        const CategoryTotals& totals = snapshot.by_category[index];
        if (totals.total() == 0) continue;
        text += "\n  ";
        text += resource_category_name(static_cast<ResourceCategory>(index));
        text += ": exact " + std::to_string(totals.exact) +
                ", estimated " + std::to_string(totals.estimated) +
                ", unknown " + std::to_string(totals.unknown);
    }
    return text;
}

}  // namespace edgeflow::resource
