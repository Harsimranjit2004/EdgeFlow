# W0 A01 — Runtime Execution Contract

**State:** `done`

A model is not a function call. Loading it is a multi-phase operation, and each phase is something the
runner must own explicitly: bytes → Program → Method → bound inputs → execution → retrieved outputs.

## What the runtime actually requires

| Phase | What it does | Where it is measured |
|---|---|---|
| Model file load | read `.pte` bytes into memory | `initialization_ms.model_file_load` |
| Program load | parse and validate the program | `initialization_ms.program_load` |
| Metadata inspection | read method names and I/O shapes | `initialization_ms.metadata_inspection` |
| Execution memory allocation | carve the planned arena | `initialization_ms.execution_memory_allocation` |
| Method load | bind a method to the program | `initialization_ms.method_load` |
| Input preparation | copy the caller's bytes into runtime-owned memory | `input_preparation_ms` |

## Acceptance criteria

- [x] The exact runtime revision is pinned rather than "whatever is checked out"
- [x] Each phase is timed separately, so a regression can be attributed
- [x] Load-once / run-many is the shape: the benchmark loads once and rebinds per iteration
- [x] `Program` and `Method` lifetimes are explicit in the runner, not global

## Evidence

`docs/evidence/m0-executorch-commit.txt` pins the checkout to `985c1ceccc8bb8b6a32294f71aeb5d2f299562f7`.
The benchmark JSON from a 50-iteration Debug run reports every phase above, e.g.
`program_load = 0.042792 ms`, `execution_memory_allocation = 0.273917 ms`.

## Limit

Timings are Debug-build and machine-specific. They are evidence that the phases exist and are separated,
not a performance claim.

**Next:** A02 — Tensor Wire Format
