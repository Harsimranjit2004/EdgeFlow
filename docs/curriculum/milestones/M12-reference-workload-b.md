# M12 — Reference Workload B

**State:** `planned`

Request-based multi-model workflow validation.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Multi-model Workflow |  | proposed |
| W2 | Pipeline Integration |  | proposed |
| W3 | Session Coordination |  | proposed |
| W4 | End-to-end Benchmarking |  | proposed |

## What this milestone must contain

- Two or more models compose through the DAG with one trace per request
- Session sharing between stages respects the lease rules
- End-to-end latency includes queue wait, not just kernel time

## Exit criteria

- One trace id spans every stage of a request
- A stage failure produces a typed partial result
- Benchmark separates load, warm and steady-state

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
