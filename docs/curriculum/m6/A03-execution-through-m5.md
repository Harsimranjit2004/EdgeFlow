# M6-A03 — Execution Orchestration Through M5

**Status:** done (host/core; ADR-0023) · **Tests:** `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest`

## Implemented
- Run preflight validates input bindings (exact declared port contract, borrow-copy bytes, no missing/unknown/duplicate/connected-port bindings) and session bindings (exact plan model pin match, valid M4 session handle, session input/output specs match declared model ports); failures occur before any M5 submission.
- Coordinator loop runs synchronously on the caller thread; all node work is submitted through `PipelineScheduler` seam to the single global M5 scheduler adapter (mode 2 best-effort unknown estimate; never manufactures a service estimate). No graph-created threads or worker pools; scheduler tasks receive inherited class/priority, capped node/run deadline offset and resource estimate bytes.
- Deterministic readiness: dependency counters/conditions evaluated when upstream terminal; ready nodes submit in stable node_id order; `max_inflight_nodes` bounds outstanding tasks. On completion, node state/output persists, dependent readiness updates, and input consumer refs release.
- Scheduler rejection -> node FAILED `scheduler_rejected` (status preserved) + propagated skip, no hang. Completion events carry handle/generation; stale/duplicate callbacks ignored without mutating terminal/closed run state (`stale_callback_count`/`duplicate_completion_count`).
- Cancellation/deadline: queued tasks cancel immediately, active tasks requested via M5 (unsupported native cancel remains pending until safe boundary, output discarded); pre-expired run deadline submits no task; active deadline triggers cancellation and terminal `DEADLINE_EXCEEDED`; run cancel terminal `CANCELLED`. All nodes reach explicit terminal state.
- M5/M4 composition: model nodes execute through bound M4 session `execute` (lease/reservation/concurrency owned by M4); pure ops/metadata nodes also execute as M5 tasks. Coordinator thread id vs M5 worker thread id asserted distinct in real M5 test.

## Evidence / acceptance
- Unit: chain readiness, fanout/fan-in under reordered completion, scheduler rejection propagation, bounded in-flight <= max, duplicate completion ignored, cancellation pending until boundary, pre-expired/active deadline, stale/duplicate handling, real M5 worker thread != coordinator, work only via scheduler.
- C11: conditional merge graph runs via M5 scheduler; missing binding/preflight failures; real TinyCNN model node runs through M5 worker and M4 session once.
