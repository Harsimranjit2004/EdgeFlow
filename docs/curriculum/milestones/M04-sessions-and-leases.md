# M4 — Sessions and Leases

**State:** `planned`

Session lifecycle, pooling, leases, cancellation and quarantine.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Session Lifecycle |  | proposed |
| W2 | Session Registry |  | proposed |
| W3 | Single-flight Loading |  | proposed |
| W4 | Session Pooling |  | proposed |
| W5 | Lease and Reference Management |  | proposed |
| W6 | Resource Eviction |  | proposed |

## What this milestone must contain

- `max_sessions` is a hard bound enforced by admission, not a hint
- Concurrent warm of one model loads one instance (single-flight)
- A session that fails twice is quarantined instead of retried forever

## Exit criteria

- Pool exhaustion returns `POOL_EXHAUSTED` within the deadline
- Stale leases are detectable and produce `STALE_VERSION`, not corruption
- Eviction never frees memory a run is still reading

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
