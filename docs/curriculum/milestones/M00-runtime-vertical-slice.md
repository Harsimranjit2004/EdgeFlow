# M0 — Runtime Vertical Slice

**State:** `done`

Prove that one real model can load, execute and return results through EdgeFlow.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| [W0](../m0/w0/README.md) | Runtime Fundamentals | A01–A06 | `done` |
| [W1](../m0/w1/README.md) | First Inference Pipeline | A01–A08 | `done` |
| [W2](../m0/w2/README.md) | Public C ABI | A01–A12 | `done` (canonical) |

W0 and W1 are this repository's teaching split of the native half; W2's catalogue is the one supplied by
the handoff. All three are catalogued with per-assignment pages and verified evidence.

## What this milestone must contain

- `examples/native/low_level_runner.cpp` loads `models/tinycnn.pte` through ExecuTorch and writes Float32 output
- `models/fixture.json` and `models/reproducibility.json` pin model + input hashes
- `scripts/run_native_parity_suite.py` compares native output to the PyTorch reference at atol 1e-5
- `core/include/edgeflow/ef_*.h` expose the same capability as a versioned C surface

## Exit criteria

- [x] `TinyCNNNumericalParity` passes 5/5 fixture pairs with the contract [1,3,32,32] f32 → [1,10] f32
- [x] `EdgeFlowEngineLifecycleTest` passes 1,000 same-process create/destroy cycles
- [x] Every W2 assignment A01–A12 is `done` and its conformance test is registered in CTest
- [x] The C ABI covers create → predict → submit → run → result → release, with an ABI version gate
- [x] The native lane is gated too: parity, negative input binding and lifecycle smoke all run in `ctest`

## Pointers

- [M0 workshop catalogue](../m0/README.md)
- [W0 — Runtime Fundamentals](../m0/w0/README.md) · [W1 — First Inference Pipeline](../m0/w1/README.md) ·
  [W2 — Public C ABI](../m0/w2/README.md)
- `docs/reference/architecture/api-design.md` — the target `ef_*` surface
- `docs/reference/architecture/lifecycle-model.md` — handle and lifecycle states
