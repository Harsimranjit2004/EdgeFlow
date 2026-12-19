# M9 — Reliability + Adaptive

**State:** `planned`

Failure handling, fallback, circuit breakers, degradation and hysteresis.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Failure Taxonomy |  | proposed |
| W2 | Retry and Recovery |  | proposed |
| W3 | Circuit Breakers |  | proposed |
| W4 | Degradation Policies |  | proposed |
| W5 | Adaptive Execution |  | proposed |

## What this milestone must contain

- Every error code has exactly one retryability verdict
- A failing backend trips a breaker and recovers with hysteresis, not flapping
- Degradation is a declared ladder (variant → cheaper variant → reduced rate)

## Exit criteria

- No retry storm: attempts are bounded and jittered
- Breaker state transitions are observable and tested
- Degraded results are marked as degraded

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
