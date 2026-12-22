# M6-A06 — Graph Conformance, Fuzzing, and M6 Gate

**Status:** host arm64 Pass; physical Android/iOS/emulator/simulator, device performance/jetsam, cross-class starvation, native cancel interruption, M7/M8 schemas **Unverified/not claimed/out of scope** (ADR-0023)
**Evidence:** `scripts/run_m6_pipeline_gate.py` -> `docs/evidence/m6/`
**Report/matrix:** `docs/m6/pipeline-gate-report.md`, `docs/m6/pipeline-gate-matrix.md`

## Implemented
- Unit fixtures: chain, independent parallel/fan-out/fan-in merge, conditional true/false/all-skipped/predicate-error, fail-fast, allow-independent, tolerate partial success, selected-branch failure, cancellation queued/running-pending, pre-expired/active deadline, scheduler rejection, duplicate late completion, bounded in-flight, real M5 worker-thread execution.
- Fuzzing: 500 deterministic malformed graph mutations (duplicate node, bad op, extra cycle edge, missing port, malformed model digest, resource over-bound, invalid direction, schema version) all rejected safely with 0 accepted (`M6_METRIC fuzz_cases 500`, `fuzz_rejected 500`).
- Deterministic replay: fixed fake-scheduler trace run twice yields identical canonical trace digest; graph/plan digest, chain and conditional output digests recorded; real M5 execution records node/worker/coordinator separation and only scheduler submit/complete events; negative controls `cycle_bypass`, `early_release`, `second_scheduler` detected.
- C11 public conformance: compile diagnostics + deterministic plan digest; conditional branch/merge through single M5 scheduler; predicate/deadline/binding preflight errors; real TinyCNN model node + scale_bias op through M5 workers using M4 session execution (golden parity max abs error **1.1920929e-07**, atol 1e-5/rtol 1e-4).
- Gate requires 3/3 M6_CASEs PASS, 3/3 negative controls DETECTED, fuzz 500/500, full host ctest **59/59**, ABI inventory **92/92**, runtime-neutral public headers, privacy scan, clean source revision; writes JSON evidence with plan/trace/output digests, fixture/source hashes, permitted claims/unverified rows. No raw inputs/outputs or private data in evidence.

## Acceptance / handoff
- Fuzzed invalid DAGs reject safely; deterministic fixed-trace execution matches golden; parallel branches merge deterministically; all node work uses the single M5 scheduler seam (no graph threads); buffers valid until consumers release; failure/cancellation follow documented policies; evidence reconstructs execution by IDs/digests without raw data.
- Handoff: M6 compiled-plan/digest, typed ports/values, branch/failure semantics and M5 execution seam feed M7 observability (full trace schema) and M8 contracts/predictor registry. Mobile rows follow post-M14 device test plan and remain Unverified.
