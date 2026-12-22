# M4-A04 — Resource Reservations and Memory Pressure

**Status:** done (host/core; ADR-0021; accounting estimates only) · **Tests:** `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest`

## Implemented
- Reuses the W5 `ResourceGovernor` as the single ledger/budget owner. Config sets `memory_budget_bytes` (>0), `safety_reserve_bytes` (< budget), per-session `model_residency_estimate_bytes` (>0), optional `runtime_overhead_estimate_bytes`, per-active-lease `working_set_estimate_bytes` (>0).
- Ledger entries: model residency (`SharedWeights` category, per-session estimate), runtime overhead (`RuntimeOverhead`), working set per active lease (`WorkingSetReservation`, pinned while active). All tagged Estimated; artifact disk blobs are not counted as resident RAM; EdgeFlow accounting bytes are not process RSS or GPU/NPU measurements and do not prevent OS OOM kills.
- Reservations happen before adapter validate/load and before lease increment; commit produces stable resource ids released exactly once on every failure, cancellation, quarantine, close and lease release path. Load failure after reservation releases both entries and closes the partial adapter once.
- Admission over effective budget returns `EF_QUOTA` with no partial load/lease started. `ef_session_manager_apply_memory_pressure(percent)` (1..100) monotonically tightens effective budget, then closes only idle READY sessions (zero leases, oldest last-used first) until accounted fits where possible; leased/loading/quarantined sessions are protected. Future admission over tightened budget fails.

## Evidence / acceptance
- Unit: reserve/commit/release exact balance; over-budget lease rejected without increment; load failure cleanup releases accounting; pressure reduces budget, evicts idle session, keeps leased session ready, rejects new lease/open EF_QUOTA; ledger categories and stats match configured estimates.
- C11: two sessions 14000 accounted; lease -> 17000; second lease EF_QUOTA; pressure 40% effective 18000 -> 10800 evicts idle s1, leased s2 stays with 10000 accounted; new lease/open EF_QUOTA; release/close -> 0; invalid pressure values rejected.
- Explicit disclaimer: no claim that accounting equals OS/GPU memory or prevents OOM/platform kill; device memory pressure signals remain Unverified.
