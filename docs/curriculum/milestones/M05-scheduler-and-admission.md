# M5 — Scheduler and Admission

**State:** `done` on host/core + additive public C ABI (ADR-0022, 2026-12-22; physical Android/iOS scheduler behavior Unverified)

Global scheduler, bounded queues, priorities and resource admission.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Scheduling Fundamentals |  | proposed |
| W2 | Priority Queues |  | proposed |
| W3 | Admission Control |  | proposed |
| W4 | Deadline Management |  | proposed |
| W5 | Cancellation and Worker Management |  | proposed |

## What this milestone must contain

- Every queue is bounded and every rejection is counted
- Priority inversion is prevented by class inheritance on shared sessions
- Deadline miss is a result, not an exception: the frame is dropped and counted

## Exit criteria

- Interactive work is never blocked behind background work
- Cancel is bounded (≤ 50 µs, no wait) and observable
- Admission decisions are exposed as first-class stats

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-22)

* Public header: `core/include/edgeflow/ef_scheduler.h` (9 additive exports; total 88) + additive task flag for absolute deadlines.
* Core: `core/src/scheduler/scheduler_policy.{h,cpp}`, `scheduler.{h,cpp}`, `scheduler_tokens.{h,cpp}`; public wrappers: `core/src/api/c_api_scheduler.cpp`; M4 governor reservations shared via session manager.
* Decision record: `docs/decisions/ADR-0022-m5-scheduler-admission.md`.
* Assignment docs: [docs/curriculum/m5/README.md](../m5/README.md) (A01–A05).
* Tests/gate: `EdgeFlowSchedulerUnitTest`, `EdgeFlowSchedulerAbiTest` (4 cases, 4 negative controls), `scripts/run_m5_scheduler_gate.py`; full host `ctest` 57/57; evidence `docs/evidence/m5/`.
* Gate report/matrix: `docs/m5/scheduler-gate-report.md`, `docs/m5/scheduler-gate-matrix.md`.
* Explicit scope notes: host arm64 only; mobile/emulator/Release/sanitizer lanes Unverified; accounting estimates only (no OOM claim); strict class precedence with within-class aging policy bound; native in-flight cancellation unsupported by ExecuTorch; adaptive policy/mobile facade out of scope.
