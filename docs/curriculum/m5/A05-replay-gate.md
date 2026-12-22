# M5-A05 — Deterministic Replay and Scheduler Gate

**Status:** host arm64 Pass; physical Android/iOS/emulator/simulator, device performance/deadline precision/jetsam, OOM prevention **Unverified/not claimed** (ADR-0022)
**Evidence:** `scripts/run_m5_scheduler_gate.py` -> `docs/evidence/m5/`
**Report/matrix:** `docs/m5/scheduler-gate-report.md`, `docs/m5/scheduler-gate-matrix.md`

## Implemented
- Deterministic replay trace of descriptor/snapshot/policy events yields identical outcomes/reasons/details; canonical serialized decisions hashed with SHA-256 (`M5_METRIC replay_trace_sha256`).
- Unit suite: policy/admission matrix, class bands/aging cap, FIFO ties, bounded per-class queues/saturation, deadlines (submit + queued expiry), reservation lifecycle/victim hints, cancellation (queued/running/cooperative/completion race), bounded workers, shutdown, output ownership; deterministic barriers/fake clock, no timing sleeps for ordering checks.
- Negative controls prove the suite catches injected violations: `over_admission`, `unbounded_queue`, `expired_start`, `cancellation_double_release` — each printed `M5_NEGATIVE_CONTROL <name> DETECTED` and required by gate.
- C11 public ABI conformance: config/policy/handle validation, admission reasons, strict/best-effort, deadlines, M4 budget reservation/release, task lifecycle/wait/output/cancel/release/stale tokens, stats, real TinyCNN session task parity (max abs error 2.23517418e-08; atol 1e-5 / rtol 1e-4).
- Gate requires 4/4 M5_CASEs PASS, 4/4 negative controls, unit/conformance OK markers, full host ctest 57/57, public ABI inventory 88/88, header runtime-neutrality scan, privacy scan; writes JSON evidence with revision/hashes/metrics/matrix/claims/unverified rows.
- Evidence is privacy-safe: request IDs, classes, reasons, times, trace hashes, no model inputs/outputs or app payloads.

## Acceptance / handoff
- Queues/workers bounded; fixed trace deterministic; expired/infeasible not started; cancellation idempotent and accounting balanced; negative controls detected; no OOM/device claims.
- Handoff: M5 scheduler `submit`/cancel/task status/output contract is the execution substrate for M6 model-call DAG nodes (single M5 scheduler, no per-graph worker pool).
