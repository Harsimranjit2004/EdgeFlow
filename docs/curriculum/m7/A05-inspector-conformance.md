# M7-A05 — Inspector and Observability Conformance

**Status:** host arm64 Pass; physical Android/iOS/emulator/simulator overhead, device performance/jetsam, M9 fallback instrumentation, production UI/mobile facade, network/cloud export **Unverified/out of scope** (ADR-0024)
**Evidence:** `scripts/run_m7_telemetry_gate.py` -> `docs/evidence/m7/`
**Report/matrix:** `docs/m7/telemetry-gate-report.md`, `docs/m7/telemetry-gate-matrix.md`

## Implemented
- Read-only inspector data model/queries (no callbacks, no live runtime pointers, no state mutation): `ef_telemetry_snapshot` (bounded ring copy oldest->newest, run/trace/event filters, returned/total/partial/incomplete), `ef_telemetry_report` (metrics/histograms/provenance), `ef_telemetry_inspect` (health, provenance, backend unknown/known, memory provenance, latest run/failure/reason, evictions/quarantines, export counters/flags), `ef_telemetry_inspect_run` (run start/end, node counts, task/session event counts, terminal statuses, pipeline duration, incomplete/partial markers).
- Known/estimated/unknown rendered distinctly: memory provenance field, backend observed/unknown counts, absent start/end -> incomplete, dropped evidence -> partial, no fabricated spans/values/backend.
- Inspector links trace spans by run/trace/node/span/parent/session/task IDs across M6 run/node, M5 admission/task, M4 session open/execute/evict/close/quarantine events. Fallback is not implemented in M4–M6 and not claimed; M9 will extend instrumentation.
- Unit suite: schema/privacy validator matrix, disabled early return, ring/drop/sampling/filter/snapshot partial, histogram/percentile/small-sample/overflow/provenance, export batch/rate/missed/buffer, real M5/M6 correlated trace with parent-span chain, rejection trace, inspector/run reconstruction, paired overhead measurement.
- C11 conformance: config/disabled/schema/privacy, ring/report/export, real TinyCNN run through M6->M5->M4 producing correlated run/node/task/session events, cold/warm executions, eviction via memory pressure 100, failed predicate and DEADLINE_EXCEEDED run inspection, golden parity max abs error **1.1920929e-07**.
- Gate requires 3/3 M7_CASE PASS, overhead metrics present/nonzero events, full host `ctest` **61/61**, ABI inventory **101/101**, runtime-neutral public headers, privacy scan, clean source revision; evidence `docs/evidence/m7/` contains IDs/states/reasons/digests/timings only, no raw inputs/outputs.

## Acceptance / handoff
- Schema round-trip/version compatibility pass; privacy tests reject prohibited fields/paths/emails/non-hex; telemetry bounded/non-blocking with drops visible; paired overhead measured with documented method; inspector distinguishes known/estimated/unknown/incomplete; a reviewer can reconstruct admission, rejection, eviction, failure, deadline and normal execution from IDs/safe fields.
- Delivers inspector/diagnostic contract for M14 packaging; device rows and external transport/analytics remain out of scope.
