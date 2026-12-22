# M5-A04 — Cancellation and Worker Ownership

**Status:** done (host/core; ADR-0022) · **Tests:** `EdgeFlowSchedulerUnitTest`, `EdgeFlowSchedulerAbiTest`

## Implemented
- Fixed global worker set (`worker_count 1..16`) owns dispatched tasks; queues hold shared task descriptors until dispatch/cancel/reject; no per-graph threads. Dispatched worker owns task execution through safe boundary; M4 owns session leases/reservations; M3 adapter reports lack of cooperative cancel for ExecuTorch.
- Queued cancellation removes task immediately, sets `CANCELLED`/`EF_CANCELLED`, reason `cancelled before dispatch`, frees queue slot, releases reservation once; duplicate cancel idempotent. Cancel after terminal is a no-op with completion winning.
- Running cancellation sets `cancel_requested` + atomic cancel flag; a cooperative-capable internal executor observes the flag (unit fake); public session tasks mark native cancellation unsupported and report pending until the call returns, then discard output and become `CANCELLED`; `cancel_unsupported_inflight_total` recorded. No kernel interruption is claimed.
- Late callbacks/results cannot publish after cancellation terminal: worker checks `cancel_requested` under scheduler lock before storing output; output discarded for cancelled tasks. Worker releases reservation exactly once for all outcomes.
- Worker/queue/task tokens: opaque token tables; stale/duplicate task handle release/cancel/status return `EF_INVALID_HANDLE`; task status after scheduler destruction returns `EF_INVALID_STATE`; scheduler destroy rejects new submit, cancels queued, requests cancel on running, joins workers at safe boundary and releases reservations.
- Cancellation timing/reasons exposed without user data; stats track cancel requests and unsupported in-flight cancellations.

## Evidence / acceptance
- Unit: queued cancel frees capacity/reservation idempotently; running unsupported pending then cancelled with discarded output; cooperative executor observes flag; completion-wins race; shutdown queued+cooperative running; reservation ledger returns to zero.
- C11: cancel completed task no-op; stale cancel/release/wait/status handle errors; real session task completes through M5 worker and output remains owned after scheduler destroy and session close.
