# M13 — Additional Runtime Adapters

**State:** `planned`

Core ML, LiteRT and other justified runtime integrations.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Core ML Adapter |  | proposed |
| W2 | LiteRT Adapter |  | proposed |
| W3 | ONNX Runtime Adapter |  | proposed |
| W4 | Cross-runtime Conformance |  | proposed |

## What this milestone must contain

- Each adapter is justified by a capability the previous one cannot provide
- All adapters pass one shared conformance suite
- Numerical parity across runtimes is measured, not assumed

## Exit criteria

- The same fixture model produces agreeing outputs within a declared tolerance
- Adapter registration refuses an SPI version mismatch
- Capability read-back matches what the adapter actually did

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
