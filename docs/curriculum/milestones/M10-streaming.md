# M10 — Streaming

**State:** `done` on host/core + additive public C ABI (ADR-0027, 2026-12-22; physical camera/native-buffer/device soak Unverified)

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

## Implemented package (2026-12-22)
* Public `core/include/edgeflow/ef_stream.h` (18 additive exports; total 151); internal `core/src/stream/stream_engine.{h,cpp}`; public processor `core/src/api/c_api_stream.cpp`.
* ADR-0027; curriculum `docs/curriculum/m10/` A01–A06; report/matrix `docs/m10/`; tests `EdgeFlowStreamUnitTest`, `EdgeFlowStreamAbiTest`; gate `scripts/run_m10_stream_gate.py`; evidence `docs/evidence/m10/`; host ctest 67/67; ABI 151/151.
* Scope notes: host fixture source/consumer only; payload bytes copied (no zero-copy claim); physical device camera/provider/native-buffer/thermal/FPS rows Unverified; multi-stream join/drift downstream M6/M11; M14 facade out of scope.
