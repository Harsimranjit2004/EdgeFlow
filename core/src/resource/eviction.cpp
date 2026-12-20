#include "resource/eviction.h"

#include <algorithm>
#include <limits>

namespace edgeflow::resource {

std::vector<EvictionRecommendation> recommend_eviction(
    const std::vector<EvictionCandidate>& candidates, std::uint64_t need_bytes) {
    std::vector<const EvictionCandidate*> evictable;
    evictable.reserve(candidates.size());
    for (const EvictionCandidate& candidate : candidates) {
        if (candidate.pinned) continue;  // active lease / in-flight buffer: never evictable
        evictable.push_back(&candidate);
    }

    std::sort(evictable.begin(), evictable.end(),
              [](const EvictionCandidate* lhs, const EvictionCandidate* rhs) {
                  if (lhs->last_used_tick != rhs->last_used_tick) {
                      return lhs->last_used_tick < rhs->last_used_tick;
                  }
                  if (lhs->amount.bytes != rhs->amount.bytes) {
                      return lhs->amount.bytes > rhs->amount.bytes;
                  }
                  return lhs->id < rhs->id;
              });

    std::vector<EvictionRecommendation> recommendations;
    if (need_bytes == 0) return recommendations;

    std::uint64_t reclaimed = 0;
    for (const EvictionCandidate* candidate : evictable) {
        recommendations.push_back(EvictionRecommendation{
            candidate->id, candidate->identity, candidate->amount, candidate->last_used_tick});
        if (reclaimed > std::numeric_limits<std::uint64_t>::max() - candidate->amount.bytes) {
            reclaimed = std::numeric_limits<std::uint64_t>::max();
        } else {
            reclaimed += candidate->amount.bytes;
        }
        if (reclaimed >= need_bytes) break;
    }
    return recommendations;
}

}  // namespace edgeflow::resource
