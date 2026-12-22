# M7-A04 — Bounded Sink, Export, and Overhead

**Status:** done (host/core; ADR-0024) · **Tests:** `EdgeFlowTelemetryUnitTest`, `EdgeFlowTelemetryAbiTest`

## Implemented
- Bounded ring capacity 16..1024 fixed at configure; records preallocated only when enabled. Full buffer policy: overwrite/drop oldest, keep newest window, increment `dropped_overflow` (losses counted explicitly; `partial_evidence` flagged). Sampling option 1..64 deterministic for `NODE_START` only with `dropped_sampled`; invalid events rejected with `dropped_invalid`.
- Hot-path emission non-blocking bounded: fixed stack event, short sink mutex, no formatting/network/disk sync/user callbacks on inference threads; owner hooks emit after owner locks; disabled path atomic early return before allocation-heavy work.
- Optional pull-based export (`ef_telemetry_export_pull`): off by default (`EF_NOT_SUPPORTED`); bounded batch 1..64; rate limit `export_min_interval_ns` (`EF_BUSY`, `rate_limited=1`, counter); buffer-bounded (`EF_QUOTA`, no partial write); revalidates closed schema/privacy per record before formatting; canonical closed `key=value` lines only (no payload/free-form strings); cursor tracks unexported records and counts overwritten/missed records; no retry queue/backoff/unbounded state. Caller owns transport; no network/disk in core.
- Shutdown/disable clears active hooks; stale handle operations return `EF_INVALID_HANDLE`; export disabled while telemetry disabled.
- Overhead measured with paired runs: 60 runs disabled vs enabled on same internal M6 two-node pure-op graph through real M5 worker; records disabled/enabled ns/run and events/run; methodology and caveat (host Debug scheduling noise; no stable speedup percentage claim) documented in evidence. Disabled path atomic check verified zero events seen/stored.

## Evidence / acceptance
- Unit: 20 events into capacity-16 ring -> 4 overflow, newest 16 retained; sampling 1/2 on 10 NODE_START keeps 5 and counts 5 dropped, other events unaffected; export batch 2, rate-limited second pull EF_BUSY, missed records counted 4, buffer-too-small EF_QUOTA/no partial; closed lines contain schema/fields only, no forbidden tokens; paired overhead metrics printed.
- C11: config validation, disabled export EF_NOT_SUPPORTED, synthetic ring/export rate/missed/privacy lines, real TinyCNN records export closed lines.
