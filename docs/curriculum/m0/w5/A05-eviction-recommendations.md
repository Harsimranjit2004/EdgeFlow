# W5 A05 — Eviction Recommendations and Safe Release

**State:** `done`

Select the resources that may be released, in a documented order, while pinned sessions, active leases
and in-flight buffers are never proposed — and accounting only decreases on a confirmed release.

## Policy (ADR-0009 D12)

- Pinned entries (`pinned = true`: active lease / in-flight buffer) are **never** candidates; owners
  change pin state via `set_pinned`.
- Order: LRU first (`last_used_tick` ascending), then size descending, then id ascending.
- `recommend_eviction(need_bytes)` (pure) and `ResourceGovernor::recommend_eviction` return the ordered
  prefix covering the need; if even all evictable resources cannot cover it, every evictable candidate
  in order. Pinned entries are excluded from both.
- The owning component closes/releases **outside** the governor lock and reports the actual release;
  the ledger then decreases on `release_resource`, exactly once.
- A candidate that becomes pinned after a recommendation is revalidated by the owner; the governor
  recomputes from current pin state on the next call.

Worked example: A unpinned tick 5 / 40; B pinned tick 1 / 30; C unpinned tick 2 / 50; D unpinned tick 2 /
60; E unpinned tick 2 / 50. Need 60 → `[D]`; need 110 → `[D, C]`; need 120 → `[D, C, E]`; need 500 →
`[D, C, E, A]`; B never listed.

## Acceptance criteria

- [x] Ordering and tie-breaks verified with a pure candidate table
- [x] Pinned exclusion / active-lease protection; `set_pinned` removes a candidate on the next call
- [x] LRU follows updated ticks (`touch_resource`)
- [x] Recommendations are advisory: snapshot unchanged until confirmed release
- [x] Confirmed release decreases accounting once; duplicate release rejected

## Evidence

`EdgeFlowResourceGovernorTest` (eviction ordering and advisory cases):
`Resource governor test passed: reservations, growth, token RAII, admission predicates, eviction ordering, safe release`

**Next:** A06 — Admission Conformance, Concurrency and Pressure
