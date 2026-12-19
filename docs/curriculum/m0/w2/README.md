# W2 — Public C ABI

The stable surface. Everything else in EdgeFlow — language facades, the CLI, adapters — is allowed to
change; this is not.

## Assignment catalogue (canonical)

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [ABI Fundamentals](A01-abi-fundamentals.md) | Opaque handles, C linkage, visibility, struct negotiation | `done` |
| A02 | [Public Headers](A02-public-headers.md) | Header layering, include hygiene, C11 usability | `done` |
| A03 | [Status and Error Handling](A03-status-and-error-handling.md) | Status codes, thread-local last error, exception boundary | `done` |
| A04 | [HandleTable](A04-handle-table.md) | Typed handle storage, public token mapping, release safety | `done` |
| A05 | [Engine Configuration](A05-engine-configuration.md) | `struct_size`/`struct_version` validation, config parsing | `done` |
| A06 | [Engine Lifecycle](A06-engine-lifecycle.md) | Create/destroy, transactional failure, C conformance | `done` |
| A07 | [Tensor Descriptors](A07-tensor-descriptors.md) | Descriptor layout, dtype, shape/strides, overflow-safe validation | `done` |
| A08 | [Buffer Ownership](A08-buffer-ownership.md) | Borrowed vs owned bytes, release callbacks, output lifetime | `done` |
| A09 | [Predictor Interface](A09-predictor-interface.md) | `ef_predictor_*`: create, warm, specs, predict | `done` |
| A10 | [Run and Execution Interface](A10-run-and-execution.md) | `ef_run_*`: submit, poll, wait, cancel, result | `done` |
| A11 | [ABI Versioning](A11-abi-versioning.md) | `ef_abi_version`, additive-only policy, frozen-header gate | `done` |
| A12 | [Conformance Testing](A12-conformance-testing.md) | C-only suite, negative matrix, cross-language build | `done` |

## Why the ordering is A01 … A12

Each rung removes a class of bug the next rung would otherwise hide:

1. **A01–A03** make it impossible to leak a C++ exception or a raw pointer into the ABI.
2. **A04–A06** make handle misuse (double destroy, foreign handle, stale id) a status code instead of
   undefined behaviour.
3. **A07–A08** make tensor data and its lifetime an explicit contract, so A09/A10 can pass buffers
   without guessing who frees them.
4. **A09–A10** are the first verbs that touch real work: a predictor and a run.
5. **A11–A12** freeze the surface and prove it from a pure-C consumer.

## The invariants this workshop exists to guarantee

| Invariant | Enforced by | Evidence |
|---|---|---|
| No exception crosses the ABI | `core/src/error/exception_boundary.h` | `EdgeFlowErrorUnitTest` |
| Null and invalid handles never crash | `core/src/api/handle_registry.cpp` | `EdgeFlowHandleRegistryUnitTest`, `EdgeFlowEngineLifecycleTest` |
| Config structs negotiate by size and version | `core/src/engine/engine_config.cpp` | `EdgeFlowEngineConfigTest` |
| Tensor metadata is validated without reading data | `core/src/tensor/tensor_validation.cpp` | `EdgeFlowTensorValidationTest` |
| Output bytes outlive the runtime call | `core/src/buffer/output_owner.cpp` | `EdgeFlowBufferUnitTest` |
| Struct layout is stable for C consumers | `tests/conformance/test_public_header.c` | `EdgeFlowPublicHeaderTest` |

## Gate for W2 completion

`ctest --test-dir build -R "EdgeFlow"` green, plus one C program (`examples/native/edgeflow_demo.c`)
that creates an engine, warms a predictor, runs once, reads the result and releases everything — using
only `<edgeflow/edgeflow.h>`.
