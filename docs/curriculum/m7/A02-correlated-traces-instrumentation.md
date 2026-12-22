# M7-A02 — Correlated Traces and Lifecycle Instrumentation

**Status:** done (host/core; ADR-0024) · **Tests:** `EdgeFlowTelemetryUnitTest`, `EdgeFlowTelemetryAbiTest`

## Implemented
- One-way hooks: global active hub with atomic disabled fast path; events built on stack; emitted only after owner locks released; sink stores copies, holds no execution handles, invokes no callbacks, cannot alter scheduler/pipeline results. Missing/dropped events represented as incomplete/partial, never fabricated.
- M4 hooks: `SESSION_OPEN` on new load (load_ns, estimated model+runtime bytes, model digest/runtime tokens) and pool hit; `SESSION_EXECUTED` on `Session::execute` (measured service time, COLD flag on first execution after load, output dtype/rank/dims metadata, working-set estimate ESTIMATED, status/reason; quarantine transition event); `SESSION_CLOSED`; `SESSION_QUARANTINED`; `SESSION_EVICTED` + `RESOURCE_PRESSURE` on memory-pressure eviction.
- M5 hooks: `ADMISSION_DECISION` on accept/reject (outcome, reason, class/priority, resource estimate, status); `TASK_STARTED`/`TASK_COMPLETE` (queue wait, service time, cancel/fail status/reason); `TASK_CANCELLED` queued and running. Task telemetry correlation fields carried internally from M6; worker sets thread-local context only around execution so M4 session events parent under the M5 task span; context cleared after.
- M6 hooks: `RUN_START`, per-node `NODE_START`/`NODE_END` (state/status/reason, queue wait/service, output metadata, model digest/runtime, estimate), `RUN_END` (run status/status/reason/duration/partial flag). Parent chain: run span -> node span -> M5 task span -> M4 session span, sharing run_id/trace_id.
- Monotonic timing for durations; queue wait vs service time vs load vs pipeline latency separated; cold/warm session execution separated; backend observed stays UNKNOWN unless evidence.
- High-volume tensor/value spans avoided (no per-value events); deterministic 1/N sampling optional for `NODE_START` only.

## Evidence / acceptance
- Unit: real M5 worker + M6 pure-op graph produces correlated run/node/admission/task events; span parent/child assertions; run inspection complete; scheduler rejection trace produces failed run/reason; disabled path zero events.
- C11: real TinyCNN run through M6->M5->M4 produces linked run/node/task/session events, cold then warm session executions, valid model digest/runtime tokens, session eviction events after memory pressure, failed predicate and DEADLINE_EXCEEDED run traces.
