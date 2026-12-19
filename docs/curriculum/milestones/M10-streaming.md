# M10 — Streaming

**State:** `planned`

Data rings, timestamps, backpressure, stream lifecycle and adapters.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Streaming Fundamentals |  | proposed |
| W2 | Ring Buffers |  | proposed |
| W3 | Timestamps and Synchronization |  | proposed |
| W4 | Backpressure |  | proposed |
| W5 | Stream Lifecycle |  | proposed |
| W6 | Platform Stream Adapters |  | proposed |

## What this milestone must contain

- A stream is a bounded ring with an explicit drop policy
- Timestamps are monotonic per stream and comparable across stages
- Backpressure is reported upstream as drops, not as unbounded latency

## Exit criteria

- Producer cannot outrun consumer without a counted drop
- End-of-stream drains and releases deterministically
- Stream stats reconcile produced, consumed and dropped counts

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
