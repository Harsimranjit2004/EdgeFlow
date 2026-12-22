# M5-A01 — Task Classes and Scheduling Policy Contracts

**Status:** done (host/core; ADR-0022) · **Tests:** `EdgeFlowSchedulerUnitTest`, `EdgeFlowSchedulerAbiTest`

## Implemented
- Versioned `ef_scheduler_config_t`, `ef_scheduler_task_desc_t`, `ef_scheduler_decision_t`, `ef_scheduler_task_status_t`, `ef_scheduler_stats_t`; policy version `EF_SCHEDULER_POLICY_VERSION = 1`. Unknown policy version rejected `EF_NOT_SUPPORTED`.
- Classes with strict bands: BACKGROUND base 0 (capacity), INTERACTIVE base 100, SYSTEM base 200; priority range 0..31; class ceiling base+63 including aged boost. Interactive is never outranked by background.
- Descriptor fields: bounded printable request_id (<=64), class, priority, deadline offset (relative to submit; optional absolute flag), service estimate + confidence 0..100, resource_bytes, strict/best-effort mode, optional M4 session + borrowed input descriptor (copied at submit), flags. Payload bytes are not stored for metadata/no-op tasks.
- Strict vs best-effort: strict rejects unknown service estimate (`ESTIMATE_UNKNOWN`, `EF_NOT_SUPPORTED`); best-effort unknown queues with `QUEUE`/`ESTIMATE_UNKNOWN` when queue/resource allow. Decisions expose outcome (`ADMIT/QUEUE/DEFER/CANCEL/REJECT/ADJUST`) and stable reason enum; policy evaluation is pure and deterministic (no side effects).
- Monotonic time source configurable internally (fake clock in tests); public clock is steady_clock; already-expired deadlines rejected before queue/resources. Queue wait, service and total metrics separated in stats/task status.

## Evidence / acceptance
- Unit: invalid class/priority/request_id/flags/policy version; strict/best-effort unknown; deadline feasibility; replay of fixed trace twice yields identical decisions and SHA-256 (`M5_METRIC replay_trace_sha256` recorded).
- C11: config/policy/handle validation; strict unknown `ESTIMATE_UNKNOWN`; best-effort unknown `QUEUE`; known estimate `ADMIT`; absolute expired `DEADLINE_EXPIRED`; infeasible `DEADLINE_INFEASIBLE`; invalid input combinations.
- Scheduler vs M4 ownership: scheduler decides/queues/dispatches; M4 owns sessions/leases/reservations/eviction; scheduler never closes sessions.
