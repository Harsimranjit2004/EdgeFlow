#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "resource/accounting.h"

namespace edgeflow::resource {

// W5-A05 — eviction recommendations (ADR-0009 D12).
//
// A recommendation is advisory: the governor decides, the owning session /
// buffer executes close or release outside the governor lock, and the ledger
// decreases only when that release is confirmed.

struct EvictionCandidate {
    std::string id;
    std::string identity;
    Amount amount;
    std::uint64_t last_used_tick = 0;
    bool pinned = false;
};

struct EvictionRecommendation {
    std::string id;
    std::string identity;
    Amount amount;
    std::uint64_t last_used_tick = 0;
};

// Pure selection: pinned candidates are never listed. Order is LRU first
// (last_used_tick ascending), then size descending, then id ascending. Returns
// the ordered prefix that reaches need_bytes; when even all evictable resources
// cannot cover the need, returns every evictable candidate in order.
std::vector<EvictionRecommendation> recommend_eviction(
    const std::vector<EvictionCandidate>& candidates, std::uint64_t need_bytes);

}  // namespace edgeflow::resource
