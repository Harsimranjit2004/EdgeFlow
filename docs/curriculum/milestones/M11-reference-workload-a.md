# M11 — Reference Workload A

**State:** `planned`

Real-time stream-based ML validation.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Real-time Workload Design |  | proposed |
| W2 | Stream Integration |  | proposed |
| W3 | Device Performance Testing |  | proposed |

## What this milestone must contain

- A camera-like stream drives a real model end to end on a device
- Frame budget is met at the target rate or drops are explained by admission stats
- Performance numbers are reproducible on a named device and build type

## Exit criteria

- p50/p95/p99 per stage are recorded with the build type that produced them
- Dropped frames are attributed to a specific admission or deadline reason
- Release numbers are never mixed with sanitizer numbers

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
