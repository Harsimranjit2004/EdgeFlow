# M4-A03 — Session Pooling and Concurrency Limits

**Status:** done (host/core; ADR-0021) · **Tests:** `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest`

## Implemented
- Pool key uses exact artifact identity/version/variant/digest + runtime identity/build + device/platform + execution config + precision/backend. Version change, config change or platform change is a distinct key; same key reuses READY or joins LOADING session.
- Bounds: `max_sessions` 1..64 (pool full -> `EF_QUOTA` before load for new key), `max_active_leases_per_session` 1..16, `max_concurrent_executions` 1..256 (no slot -> `EF_BUSY` before adapter call). Stats expose configured budget, active counters, load attempts, pool hits, single-flight joins, failures, pressure events and max observed executed concurrency.
- Adapter concurrency is serialized per session (M3 adapter evidence: synchronous, not thread-safe). Global execution slot bounds total simultaneous adapter calls. Unknown/additional backend concurrency is never inferred from registry locking.
- Active-leased sessions are never evicted; pressure eviction considers only READY sessions with zero leases. No fairness/priority queue: M5 owns global scheduling.

## Evidence / acceptance
- Unit: pool capacity 1 rejection for new key while same key hits; config change distinct key; shutdown/drain removes entry and later key loads fresh; global execution cap 1 rejects concurrent lease execution with `EF_BUSY` and preserves max observed concurrency 1; serialized execution barrier ensures no concurrent adapter entry.
- C11: concurrent open single load; version/config distinct keys; max_sessions=1 -> `EF_QUOTA` for v2/new config while v1 key hit works; close frees capacity.
