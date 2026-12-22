# ADR-0022 — M5 Scheduler and Admission

**Status:** accepted · **Date:** 2026-12-22 · **Owner:** Harsimranjit Singh
**Extends:** ADR-0021 (M4 sessions/leases, resource governor), ADR-0020 (M3 adapter cancellation evidence)

## Context

M4 provides keyed sessions, leases, reservations and resource-accounting budget. M5 must be the one global scheduler that decides which work is admitted/ordered and owns a fixed worker set, while M4 remains the owner of sessions, leases, reservations and eviction. M6 will submit ready model-call nodes to this single scheduler; M5 must never create per-graph threads and must not claim OS memory control or device evidence.

## Decision

### M5-A01 Task classes and policy contracts

* Additive C ABI `core/include/edgeflow/ef_scheduler.h` (9 exports, inventory 88), policy/config/task/decision/task-status/stats versioned structs, policy version `EF_SCHEDULER_POLICY_VERSION = 1`.
* Classes with strict priority bands: `BACKGROUND` base 0, `INTERACTIVE` base 100, `SYSTEM` base 200; priorities are `0..31`; aging raises effective priority up to class ceiling `base + 63`. Interactive is never outranked by background. Aging/starvation protection is within-class by policy v1; continuous higher-class load may defer lower classes (explicit policy bound, not claimed across classes).
* Task descriptor fields: bounded printable `request_id` (<=64), class, priority, deadline offset (relative to submit; optional `EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE` for absolute monotonic ns), service estimate + confidence `0..100` (known iff estimate >0 and confidence >= `estimate_confidence_min`), accounted `resource_bytes`, strict/best-effort mode, optional M4 session + borrowed input descriptor (copied at submit), flags. No payload data stored for metadata tasks.
* Strict policy rejects unknown service estimate (`ESTIMATE_UNKNOWN`); best-effort with unknown estimate may queue with explicit `QUEUE`/`ESTIMATE_UNKNOWN`. Policy evaluation is pure and deterministic for identical descriptor/snapshot/config; decisions carry outcome (`ADMIT/QUEUE/DEFER/CANCEL/REJECT/ADJUST`) and stable reason codes.
* Monotonic clock: internal scheduler accepts a clock function; public API uses `steady_clock`; tests use a fake deterministic clock. Expired deadlines rejected before queue/resources. Queue wait, service, and end-to-end fields are reported separately.

### M5-A02 Bounded queues, priority and aging

* Per-class bounded queues (`1..1024` each, configured) store shared task descriptors only (no tensor payloads). Enqueue assigns monotonic sequence; equal effective priority tie-break is FIFO sequence.
* Selection: strict class precedence then highest effective priority within class, capped aging boost = `min(class_ceiling - priority, intervals * boost_per_interval)`; integer/saturating math prevents overflow. Queue full -> `EF_QUOTA`/`QUEUE_FULL` with per-class counts; no silent drops.
* Queued tasks whose deadline passes are purged to terminal `CANCELLED` with `result_status = EF_TIMEOUT`, reason `deadline_expired while queued`, reservation released, capacity freed, counted in `expired_removed_total`.
* Metrics: per-class/queued/running/admitted/queued-outcome/completed/failed/cancelled/expired/rejected counters, reject breakdown, cancel counters, max/total queue wait and service times, max observed running.

### M5-A03 Deadline and resource-aware admission

* Ordered checks: descriptor/policy validity; expired deadline; strict unknown estimate; deadline feasibility (`service_estimate + queue_wait <= remaining`, using conservative known estimate; no manufactured queue-wait estimate from unsupported data); resource check against M4 governor's effective budget and accounted bytes; per-class queue capacity; best-effort unknown -> queue.
* Oversize (`resource_bytes > effective budget`) -> `EF_QUOTA`/`OVERSIZE`; budget exhausted (`accounted + request > effective`) -> `EF_QUOTA`/`BUDGET_EXHAUSTED`; resource request without M4 governor -> `EF_NOT_SUPPORTED`/`RESOURCE_UNAVAILABLE`.
* Scheduler asks the M4 `ResourceGovernor` to reserve/commit `resource_bytes` before enqueuing/dispatch (ledger category `WorkingSetReservation`, pinned), releasing exactly once on complete/fail/cancel/shutdown. Rejections optionally include safe victim ids from `recommend_eviction` in decision detail; the scheduler never closes/evicts sessions itself. Accounting bytes are estimates, not OS RSS/GPU memory; no OOM-prevention claim.
* Rejection/cancel releases any reservation exactly once; stale budget/accounting is checked under scheduler + governor locks (no second governor).

### M5-A04 Cancellation and worker ownership

* One fixed worker set (`worker_count 1..16`) owns dispatched tasks; coordinator/queue owns queued task descriptors. No per-graph threads.
* Queued cancel removes entry immediately, sets `CANCELLED`/`EF_CANCELLED`, releases queue slot + reservation once, notifies waiters; duplicate cancel idempotent. Running cancel sets `cancel_requested` + atomic `cancel_flag`; cooperative executor support is an internal capability (public session tasks set unsupported because ExecuTorch adapter reports no cooperative cancel). Unsupported in-flight cancellation remains pending; when native work returns, output is discarded and terminal state becomes `CANCELLED`, counted in `cancel_unsupported_inflight_total`. Completion wins if the task already reached a terminal state; cancel after completion is a no-op.
* Late results never publish after terminal cancellation; worker releases reservation exactly once and notifies waiters. Task output is taken exactly once via `ef_scheduler_task_take_output` (no-op/failed/cancelled/no-output -> `EF_NOT_FOUND`; wrong state -> `EF_INVALID_STATE`), owned by caller and valid after task/scheduler release.
* Shutdown stops accepting submissions (`EF_INVALID_STATE`/`SHUTTING_DOWN`), cancels queued tasks, requests cancellation on running tasks, joins workers after in-flight work reaches its safe boundary, releases all task reservations. Scheduler destroy releases token; task tokens held after destroy report `EF_INVALID_STATE` rather than dereferencing freed state.

### M5-A05 Deterministic replay and gate

* `tests/unit/test_scheduler.cpp` covers policy/admission matrix, deterministic replay trace (identical decisions + SHA-256 in metrics), class bands/aging cap, FIFO ties, per-class saturation, queued/running/cooperative cancellation, completion/cancel race, deadline expiry, reservations/oversize/budget/victims, bounded workers, failed execution, shutdown and output ownership. Negative controls inject over-admission, unbounded queue, expired start and cancellation double-release and prove the checker detects each (`M5_NEGATIVE_CONTROL ... DETECTED`).
* `tests/conformance/test_scheduler_abi.c` (C11 public ABI) covers config/policy/handle validation, admission reason codes, strict/best-effort unknown estimate, absolute expired/infeasible deadlines, M4 budget reservation/release, oversize/no-governor rejection, task lifecycle/wait/stats/release/stale tokens, and one real TinyCNN session task executed by M5 workers through M4 sessions (golden parity atol 1e-5 / rtol 1e-4, max abs error 2.23517418e-08).
* Gate `scripts/run_m5_scheduler_gate.py` requires 4 M5_CASEs PASS, 4 negative controls DETECTED, unit + conformance OK markers, full host ctest 57/57, inventory 88/88, header runtime-neutrality and privacy scans; evidence `docs/evidence/m5/{scheduler-gate.json,m5-conformance.log}`.
* Matrix binds host claims to host arm64, policy v1, M4 manager governor config; physical Android/iOS/emulator/simulator, device performance/deadline precision/jetsam, OOM prevention, learned policy and mobile facade are Unverified/not claimed/out of scope.

## Public ABI additions

`ef_scheduler.h` adds 9 `EF_API` exports and additive `EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE`; no new status codes; no existing symbol/signature/struct changed; runtime-neutral public headers; frozen 21-function facade boundary untouched.

## Consequences / risks

* Strict class bands mean background work can be deferred indefinitely under continuous interactive/system load; aging prevents within-class starvation only. This is the explicit policy v1 bound; an adaptive/weighted cross-class policy is future work.
* Accounting estimates via M4 governor are conservative and double-count task resource request plus M4 session lease working set; they are not RSS/GPU measurements.
* In-flight native cancellation is not supported by the current ExecuTorch adapter; cancellation is pending until the call returns, then output is discarded. No kernel interruption is claimed.
* Fixed worker threads belong to M5; destroying scheduler joins workers and can wait for an unsupported running task to finish naturally.
* Device/OS-specific deadline precision, jetsam/OOM and mobile scheduling evidence remain Unverified.

## Evidence / references

* Tests: `EdgeFlowSchedulerUnitTest`, `EdgeFlowSchedulerAbiTest` (4 cases; max abs parity error 2.23517418e-08).
* Gate: `python3 scripts/run_m5_scheduler_gate.py`; evidence `docs/evidence/m5/`.
* Report/matrix: `docs/m5/scheduler-gate-report.md`, `docs/m5/scheduler-gate-matrix.md`.
* Curriculum: `docs/curriculum/m5/README.md` + A01–A05; milestone `M05-scheduler-and-admission.md`.
