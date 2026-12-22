# M4-A05 — Drain, Close, Cancellation and Quarantine

**Status:** done (host/core; ADR-0021) · **Tests:** `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest`

## Implemented
- `ef_session_close` idempotent: READY idle closes immediately; READY with leases -> DRAINING blocks new leases (`EF_BUSY`) while existing leases may execute/release, and adapter closes exactly once after last lease; LOADING sets close_requested so the load thread aborts, closes any adapter, releases reservations and fails waiters with `EF_INVALID_STATE`; QUARANTINED closes once idle.
- Quarantine: automatic after `quarantine_failure_threshold` consecutive adapter execution failures (success resets count); explicit `ef_session_quarantine` accepts bounded printable reason. State QUARANTINED blocks leases/execution, releases adapter/resources once active leases reach zero, remains unavailable in the pool until `ef_session_close`; recovery = close + reopen fresh attempt.
- `ef_session_manager_shutdown` rejects new opens and requests close on every session; returns EF_OK only when pool empty, else EF_BUSY while leases/loads drain. `ef_session_manager_destroy` releases the manager token and best-effort closes; sessions with active leases stay valid through handle/lease references.
- Late completions cannot resurrect closed sessions: closed entries are removed from the pool; handles/leases reference shared state only; token store rejects stale and double-released handles. Close/adapter cleanup is exact-once with reverse-order release and reservation ledger release.
- Cancellation is cooperative only at operation boundaries; queued work/scheduler cancellation is M5; in-flight kernel interruption is not claimed. Adapter close failure path still releases EdgeFlow reservations and reports closed state without falsifying reservation success.

## Evidence / acceptance
- Unit: close during load via shutdown cancels and cleans once; two-lease drain; duplicate release/close; quarantine blocks and recovery reopens; adapter close failure cleanup counts; no leaks/underflow/deadlock across deterministic barriers.
- C11: shutdown with active lease EF_BUSY then OK after release; explicit quarantine state/reason/resources released/lease+execute+open rejected; close+reopen fresh load_attempt and parity; double close/release safe; invalid reason rejected.
