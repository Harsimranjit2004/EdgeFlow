# M5 — Scheduler and Admission (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0022; physical
Android/iOS scheduler behavior **Unverified** — host arm64 only). **Branch:**
merged to `main` (formerly `m5-scheduler-admission`).

M5 is the single global scheduler/admission layer over M4 sessions/leases and
the M4 resource governor. M6 submits ready model-call nodes to this scheduler.

| Assignment | Page | Result |
|---|---|---|
| A01 Task Classes and Scheduling Policy Contracts | [A01](A01-task-classes-policy.md) | Classes/priority bands, strict/best-effort, deterministic reason taxonomy |
| A02 Bounded Queues, Priority and Aging | [A02](A02-bounded-queues-priority-aging.md) | Per-class caps, priority+FIFO, capped within-class aging, saturation stats |
| A03 Deadline and Resource-Aware Admission | [A03](A03-deadline-resource-admission.md) | Conservative deadline feasibility, M4 reservation/victims, EF_QUOTA reasons |
| A04 Cancellation and Worker Ownership | [A04](A04-cancellation-workers.md) | Fixed workers, queued removal, pending/cooperative cancel, exact-once release |
| A05 Deterministic Replay and Scheduler Gate | [A05](A05-replay-gate.md) | Replay trace hash, unit/conformance suites, negative controls, gate |

Additive public ABI: `core/include/edgeflow/ef_scheduler.h` (9 exports;
inventory 88). Accounting bytes are estimates, not OS RSS/GPU/OOM guarantees.
Unverified/not claimed: physical Android/iOS/emulators/simulators, device
deadline precision/performance/jetsam, exact OS memory control, learned policy,
mobile facade. Evidence: `docs/evidence/m5/`; report/matrix: `docs/m5/`.
