# M5 — Scheduler and Admission

**State:** `planned`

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
