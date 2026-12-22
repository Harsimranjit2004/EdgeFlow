# M5-A03 — Deadline and Resource-Aware Admission

**Status:** done (host/core; ADR-0022; accounting estimates only) · **Tests:** `EdgeFlowSchedulerUnitTest`, `EdgeFlowSchedulerAbiTest`

## Implemented
- Ordered checks: descriptor/policy validity; expired deadline (`DEADLINE_EXPIRED`); strict unknown estimate; deadline feasibility (`service_estimate + queue_wait <= remaining`, conservative known estimate; queue wait is not manufactured when unknown); oversize/resource checks against M4 governor effective/accounted budget; per-class queue capacity; best-effort unknown -> queue.
- Resource reservation through the M4 `ResourceGovernor` (shared from `ef_session_manager_t` config) before queue/dispatch: category `WorkingSetReservation`, tagged Estimated, pinned; exact-once release on completion/failure/cancel/shutdown. Scheduler never closes/evicts sessions; on `BUDGET_EXHAUSTED`/`OVERSIZE` decision detail may list safe victim ids from `recommend_eviction` (scheduler only suggests).
- Unknown/absent governor with `resource_bytes > 0` rejects `EF_NOT_SUPPORTED` / `RESOURCE_UNAVAILABLE` (unknown facts never optimistically admitted). Oversize -> `EF_QUOTA` / `OVERSIZE`; accounted budget insufficient -> `EF_QUOTA` / `BUDGET_EXHAUSTED`; both return explicit decision and stats (`oversize_rejects`, `budget_rejects`).
- Expired/infeasible tasks never start and consume no session/runtime resources. Reservation rollback on rejection/cancel/failure verified.
- Estimates vs OS memory explicitly separated: accounting bytes are EdgeFlow estimates, not RSS/GPU measurements; no OOM-prevention claim.

## Evidence / acceptance
- Unit: oversize; budget exhausted with idle unpinned victim suggestion; no-governor rejection; reservation committed once and released on cancel/completion/failure/shutdown; queued expiry frees reservation; deadline infeasible with known estimate and queue wait; strict/best-effort unknown.
- C11: effective budget 90000 from M4 manager 100000/safety 10000; oversize 200000 -> `OVERSIZE`; accepted 4000 reservation raises M4 accounted bytes then returns to baseline after completion; no-manager scheduler rejects resource request `RESOURCE_UNAVAILABLE`; expired/infeasible deadlines rejected before queue.
