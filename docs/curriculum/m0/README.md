# M0 — Runtime Vertical Slice

**Outcome:** one real model loads, executes and returns results through EdgeFlow.

M0 is delivered in nine workshops. Only W2's assignment list is canonical; W0, W1, W3, W4, W5, W6,
W7 and W8 are the repository's proposed teaching split of the same outcome.

| Workshop | Subject | Assignments | State |
|---|---|---|---|
| W0 | [Runtime Fundamentals](w0/README.md) — memory, tensors, allocators, ExecuTorch's contract | A01–A06 | `done` |
| W1 | [First Inference Pipeline](w1/README.md) — export, fixtures, native run, parity, benchmark | A01–A08 | `done` |
| W2 | [Public C ABI](w2/README.md) — the stable surface this SDK is sold on | A01–A12 | `done` (canonical) |
| W3 | [Real ExecuTorch Adapter](w3/README.md) — the real runtime behind `ExecutionInterface` and the C ABI | A01–A09 | `done` |
| W4 | [Compatibility Resolver](w4/README.md) — requirements vs capability evidence, ranked with reasons | A01–A06 | `done` |
| W5 | [Resource Admission Policy](w5/README.md) — accounting envelope, reservations, admission, eviction recommendations | A01–A06 | `done` |
| W6 | [Reproducible Host CI](w6/README.md) — fresh configure, fixture verification, gates, sanitizer matrix, pipeline | A01–A05 | `done` |
| W7 | [Mobile Device Integration](w7/README.md) — Android/iOS/React Native facades over the 21-function C ABI | A01–A05 | `done` (physical-device smoke unverified) |
| W8 | [M0 Integration Gate](w8/README.md) — evidence freeze, public-path real-model E2E, mobile matrix, failure/resource gate, go/no-go | A01–A05 | `done` — closed **Go with owner scope exception** (ADR-0017; Android device rows deferred to M1) |

## Two halves, one milestone

M0 has a native half and an ABI half, and they must not be confused:

* The **native half** already works. `examples/native/low_level_runner.cpp` loads `models/tinycnn.pte`,
  binds `[1,3,32,32]` Float32 input, runs the method, and writes `[1,10]` Float32 output. Numerics are
  checked against a PyTorch reference by `scripts/run_native_parity_suite.py`, and lifecycle stress by
  `scripts/run_lifecycle_stress.py`.
* The **ABI half** is what W2 builds: the same capability expressed as a versioned C surface with
  opaque handles, status codes, tensor descriptors and owned buffers. A01–A12 are done.

## W0 and W1 evidence trail

The repository already carries the artifacts those workshops would produce:

| Artifact | File |
|---|---|
| Model export | `scripts/export_tinycnn.py` |
| Deterministic fixtures | `scripts/generate_reference_fixtures.py`, `models/fixture.json` |
| Reproducibility manifest | `models/reproducibility.json` |
| Native runner | `examples/native/low_level_runner.cpp`, `examples/native/process_memory.h` |
| Parity checker | `scripts/verify_numerical_parity.py` |
| Parity suite | `scripts/run_native_parity_suite.py` |
| Negative input binding | `scripts/run_input_binding_negative_test.py` |
| Lifecycle stress | `scripts/run_lifecycle_stress.py` |
| Allocator experiments | `experiments/executorch_allocator.cpp`, `experiments/hierarchical_allocator.cpp`, `experiments/arena_allocator.cpp` |
| C ABI experiment | `experiments/c_abi/` |

## M0 exit criteria

- [x] A real ExecuTorch model executes through the native runner with numerical parity at atol 1e-5.
- [x] Fixtures and model hashes are recorded so the run is reproducible.
- [x] Engine lifecycle is safe across 1,000 create/destroy cycles in one process.
- [x] The public C ABI covers create → predict → submit → run → result → release (A09, A10).
- [x] ABI versioning and conformance are explicit and tested (A11, A12).
- [x] A C program and a C++ program use only the public headers and pass (`tests/conformance/`,
      `tests/test_edgeflow.cpp`). No CI pipeline exists yet; `scripts/run_conformance.sh` is the local
      equivalent and runs every lane.

## Order of work

A new assignment starts only after the previous one's conformance test is green. The dependency chain
inside W2 is A01 → A02 → A03 → (A04, A05) → A06 → A07 → A08 → A09 → A10 → A11 → A12.
