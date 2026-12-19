# M3 — Runtime Adapter

**State:** `planned`

Runtime abstraction, compatibility resolution, capabilities and error mapping.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Runtime Adapter Architecture |  | proposed |
| W2 | Runtime Discovery |  | proposed |
| W3 | Runtime Compatibility |  | proposed |
| W4 | Backend Selection |  | proposed |
| W5 | Runtime Error Mapping |  | proposed |
| W6 | Adapter Conformance |  | proposed |

## What this milestone must contain

- `ExecutionInterface` is the internal seam every runtime implements
- Capacity is described as constraint sets plus an observed read-back, never as a forced backend
- Vendor errors map into the EdgeFlow status/code taxonomy with the vendor number preserved

## Exit criteria

- A second adapter passes the same adapter conformance suite as the first
- Unsupported dtype/op is reported before execution, not as a crash
- `native_code` survives into the error value seen by the caller

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
