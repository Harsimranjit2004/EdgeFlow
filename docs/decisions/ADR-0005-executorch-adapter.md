# ADR-0005 — ExecuTorch adapter contract (W3-A01)

**Status:** implemented (W3-A01…A09) · **Date:** 2026-12-19 · **Scope:** M0 / W3 — Real ExecuTorch Adapter
**Assignment:** W3-A01 — Adapter Boundary and Contract

## Context

Until W3, the C ABI (`ef_predictor_*`, `ef_run_*`) is proven only against
`tests/fixtures/mock_executor.h`. The real ExecuTorch call sequence exists only in
`examples/native/low_level_runner.cpp`. W3 puts that sequence behind the runtime-neutral
`ExecutionInterface` seam without exposing ExecuTorch through `core/include/edgeflow/` or
through the exported symbol table.

This ADR freezes the internal contract **before** any ExecuTorch code is linked. It changes
no public header and no exported symbol.

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | `ExecutionInterface` is unchanged: `input_spec()`, `output_spec()`, `warm()`, `execute(const Buffer&)` | Already runtime-neutral and sufficient; adding lifecycle verbs would reopen ADR-0002 |
| D2 | The adapter lives in `core/src/adapter/executorch/`. Its header uses pimpl (`struct Impl`) so no ExecuTorch header or type appears in any EdgeFlow header | The public headers are the product; nothing from `core/src/` may appear in them |
| D3 | The adapter is a **separate static library** `edgeflow_executorch_adapter`, linked `PRIVATE` to the ExecuTorch imported targets, with the portable-ops archive force-loaded. `libedgeflow` itself never links ExecuTorch | The core library and all EdgeFlow tests keep building without ExecuTorch; no ET symbol leaks |
| D4 | A model is addressed by path in M0. `ExecuTorchAdapter(model_path, method = "forward", method_arena_bytes = 4 MiB, temp_arena_bytes = 1 MiB)` takes a `.pte` file. A built-in resolver (`register_builtin_resolver()`) maps a `model_name` that names an existing `.pte` file to an adapter through `Engine::set_executor_resolver`; explicit `register_executor` entries always win. M1's model registry replaces path-as-name | `ExecutorFactory` takes no arguments and `register_executor` is internal; a pure-C caller can only pass a string to `ef_predictor_create`, so the string must be resolvable |
| D5 | Tensor specs are derived from `program.method_meta(method)`: exactly one input and one output, both `Tag::Tensor`, rank 1..8, positive dimensions, contiguous row-major `dim_order`, a scalar type that maps to an `ef_dtype_t`, and `nbytes == element_count * dtype_size`. Anything else is `EF_NOT_SUPPORTED` at construction | Metadata-driven validation; no TinyCNN-specific shapes in the adapter |
| D6 | `warm()` runs one throwaway execution over a zero-filled input of `input_spec().byte_count` and discards the output; idempotent; failures propagate | Honest priming: there is no separate ET kernel warm-up step that could silently fail |
| D7 | Planned buffers are sized from `meta.memory_planned_buffer_size(i)`. Method arena defaults to 4 MiB and temp arena to 1 MiB (the runner's proven values), both constructor parameters. Exhaustion is `EF_OUT_OF_MEMORY`; there is no silent heap fallback | Capacity must be owned and reported; the runner's numbers are the measured minimum for TinyCNN |
| D8 | ExecuTorch errors are mapped by `map_et_error()` to existing `ef_status_t` values and thrown as `edgeflow::error::StatusError`, which `error::boundary` converts to a status + message. Raw ET enum values never cross the C boundary | Stable status vocabulary; no ET type in a public header |
| D9 | The adapter is **not** thread-safe. `Predictor` serialises every call under `execution_mutex_`. `execute()` constructs a fresh `TensorImpl`/`EValue` around the input and binds it before every run, so a previous call's EValue is never read | Matches `ExecutionInterface`'s documented lack of thread-safety promise |

## Operation contract (validate / load / run / close)

| Operation | Preconditions | Success | Failure (status + where) |
|---|---|---|---|
| **validate** (construction) | model path non-empty, method name non-empty, arena sizes in `1..UINT32_MAX` | — | `EF_INVALID_ARGUMENT` (empty path/method, bad arena) |
| **open model** | readable `.pte` file | `FileDataLoader` held by the adapter | `EF_NOT_FOUND` (missing file / access) |
| **load program** | loader loaded | `Program` held; loader outlives it | `EF_RUNTIME_ERROR` (invalid program), else mapped ET error |
| **load metadata** | program loaded, method exists | input/output `TensorSpec` + scalar types copied; binding arrays built | `EF_INVALID_ARGUMENT` (no such method — ExecuTorch reports it as `InvalidArgument`), `EF_NOT_SUPPORTED` (counts, tags, rank, dtype, layout, byte-count mismatch) |
| **allocate** | specs valid | planned buffers from metadata, method arena, temp arena, three allocators, `MemoryManager` | `EF_OUT_OF_MEMORY` (allocation failure); nothing published |
| **load method** | allocators ready | `Method` loaded through `MemoryManager` | mapped ET error; partial construction unwinds |
| **run** (`execute`) | input `Buffer` size == `input_spec.byte_count` | bind → execute → validate output tensor → copy into a new owned `Buffer` | `EF_INVALID_ARGUMENT` (size mismatch), mapped ET error on `set_input` / `execute` / `get_outputs`, `EF_RUNTIME_ERROR` (output not a tensor / wrong dtype, shape or byte count / null storage) |
| **warm** | loaded adapter | one throwaway execute; idempotent | same statuses as **run** |
| **close** (destruction) | — | members destroyed in the documented reverse order | none (noexcept) |

Public statuses a caller can observe from the adapter: `EF_OK`, `EF_INVALID_ARGUMENT`,
`EF_OUT_OF_MEMORY`, `EF_NOT_FOUND`, `EF_NOT_SUPPORTED`, `EF_RUNTIME_ERROR` — all pre-existing
values; no new status code is added.

## Tensor input/output ownership

* **Input** is borrowed for the duration of `execute()`. `TensorImpl` wraps the caller's
  `const` bytes (the non-const ET API only reads them). For memory-planned inputs
  `set_input` copies into the Method's planned storage; for other inputs the pointer stays
  valid until `execute()` returns — both satisfy ADR-0001's "borrowed for the duration of
  the call".
* **Output** is copied with `Buffer::copy_from()` before `execute()` returns, so it is
  independent of the Method arena and stays valid after the adapter is destroyed.
* On any failure nothing is published; a non-`Ok` `execute` / `get_outputs` throws and no
  output bytes are returned.

## Error mapping (`map_et_error`)

| ExecuTorch `Error` | `ef_status_t` |
|---|---|
| `Ok` | `EF_OK` |
| `InvalidArgument`, `InvalidType`, `InvalidState` | `EF_INVALID_ARGUMENT` |
| `MemoryAllocationFailed`, `OutOfResources`, `DelegateMemoryAllocationFailed` | `EF_OUT_OF_MEMORY` |
| `NotFound`, `AccessFailed` | `EF_NOT_FOUND` |
| `NotSupported`, `NotImplemented`, `OperatorMissing`, `DelegateInvalidCompatibility` | `EF_NOT_SUPPORTED` |
| everything else (incl. `InvalidProgram`, `InvalidExternalData`, `Internal`, `DelegateInvalidHandle`) | `EF_RUNTIME_ERROR` |

## Ownership and destruction order

Construction order (declaration order in `Impl`); destruction is the exact reverse, which
C++ member order guarantees:

```
model_path / method_name (strings)
FileDataLoader result      (Program holds a pointer to it)
Program result             (Method holds a pointer to it)
method arena bytes
planned buffer bytes
planned spans (views over the planned buffers)
planned memory view (view over the spans)
temp arena bytes
method MemoryAllocator
planned HierarchicalAllocator
temp MemoryAllocator
MemoryManager              (points at the three allocators)
Method result              (loaded through the MemoryManager)
input/output TensorSpec + input binding arrays (sizes / dim_order / strides)
```

A failed construction throws before the adapter object is published; no handle is
registered and no partial state escapes.

## Proposed names and signatures (all internal; none in a public header)

| Path | Symbol | Role |
|---|---|---|
| `core/src/adapter/executorch/executorch_adapter.h` | `class edgeflow::adapter::executorch::ExecuTorchAdapter final : public ExecutionInterface` with `std::unique_ptr<Impl> impl_` | the adapter; constructor `(std::string model_path, std::string method_name = "forward", std::size_t method_arena_bytes = 4 MiB, std::size_t temp_arena_bytes = 1 MiB)` |
| `core/src/adapter/executorch/executorch_error.h` | `ef_status_t map_et_error(::executorch::runtime::Error) noexcept` | the table above |
| `core/src/adapter/executorch/register_builtin.h` | `void register_builtin_resolver()` / `void clear_builtin_resolver()` | `.pte`-path resolver installed on `Engine` |
| `core/src/engine/engine.h` | `using ExecutorResolver = std::function<std::shared_ptr<ExecutionInterface>(const std::string&)>`; `static void Engine::set_executor_resolver(ExecutorResolver)` | fallback consulted only when no explicit factory is registered under the name |
| `core/src/error/status_error.h` | `class edgeflow::error::StatusError : public std::runtime_error` carrying `ef_status_t` | caught by `error::boundary` before `std::exception` |

## Build integration (W3-A02)

* `EDGEFLOW_ENABLE_EXECUTORCH_ADAPTER` (default `ON`) builds the static library.
* ExecuTorch include directories and libraries are `PRIVATE`; the registration-only
  portable-ops archive is force-loaded via an `INTERFACE` link option so consumers' final
  link contains the operator registrations.
* A C client still compiles with `-Icore/include` alone; `ef_engine_create` →
  `ef_predictor_create(engine, "<path>.pte", &p)` → `ef_predictor_predict` is the whole
  public surface.

## Scope of W3-A01

In: this contract, the decision table, the error table, the proposed names/signatures, and a
fake-adapter contract test that drives the existing seam (`tests/unit/test_adapter_contract.cpp`,
CTest `EdgeFlowAdapterContractTest`) so the lifecycle is proven before ExecuTorch is linked.

Out: any ExecuTorch code or CMake target (A02 onward), any change to `core/include/edgeflow/`,
any change to the exported symbol set.

## Evidence required to close W3 (A09)

* `EdgeFlowExecuTorchAdapterTest` (C++ unit): specs from metadata, numerical parity
  (atol 1e-5 / rtol 1e-4 against `models/expected.f32`), rebind/two-inputs, output
  independence after a second execute and after adapter destruction, corrupt model error,
  size mismatch rejected before execute, 100 construct/execute/destroy cycles.
* `EdgeFlowPredictorExecutorchAbiTest` (C11 conformance): engine create → predictor create
  by `.pte` path → input spec → predict → buffer compare → release; plus submit/wait/result.
* Conformance across `build`, `build-release`, `build-sanitize`, `build-tsan`
  (`scripts/run_conformance.sh`). Prebuilt ExecuTorch archives are not instrumented.
