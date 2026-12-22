# M4-A02 — Leases and Exact Version Pinning

**Status:** done (host/core; ADR-0021) · **Tests:** `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest`

## Implemented
- Opaque lease tokens registered in the private token store (public pointer is a token key, never dereferenced). Unique per-session lease id; release takes the token atomically so double/stale/foreign release returns `EF_INVALID_HANDLE`.
- Acquire only in READY; DRAINING -> `EF_BUSY`; limit -> `EF_BUSY`; CLOSED/QUARANTINED/LOADING -> `EF_INVALID_STATE`; working-set reservation over budget -> `EF_QUOTA` with no active-lease increment. Reservation committed as a pinned ledger entry before active count increments.
- Release sets the lease inactive, decrements active count exactly once, releases the working-set entry, and finalizes close/resources only for DRAINING or QUARANTINED at zero active leases.
- Exact pinning: lease and session are bound to the resolution's exact model version/variant/manifest digest/artifact identity and runtime build. M1 activation of v2 leaves a v1 session/lease executing the v1 identity; new opens resolve to the new identity as a distinct key.
- Public execution under a lease validates the input descriptor against the loaded contract, borrows input bytes for the call, requires a global execution slot, serializes adapter access per session, and returns an independently owned `ef_buf_t`. Outputs remain readable after later calls, close, and lease release because outputs have their own owner and do not pin the session.
- Lease protection is lifetime/accounting only, not adapter thread-safety: one session's adapter calls are serialized; multiple leases may exist for accounting/lifetime but never execute concurrently on one adapter.

## Evidence / acceptance
- Unit: acquire/release balance through success/failure; duplicate release `EF_INVALID_HANDLE`; working-set accounting increments/decrements exactly; output buffer readable after close; close with two leases blocks new leases and adapter close until last release; lease id stale after close.
- C11: two leases then close -> DRAINING; third lease `EF_BUSY`; both leases execute golden TinyCNN; releases drain and close adapter once; stale token release/execute -> `EF_INVALID_HANDLE`; output retained across close.
