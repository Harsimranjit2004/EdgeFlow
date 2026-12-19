# W3 — Real ExecuTorch Adapter

**State:** `done` · **Milestone:** M0 · **Assignments:** A01–A09

W2 proved the C ABI against a mock executor. W3 puts the real ExecuTorch call sequence
(`examples/native/low_level_runner.cpp`) behind the runtime-neutral `ExecutionInterface` seam so
`ef_predictor_create(engine, "<path>.pte")` → `ef_predictor_predict` returns the real TinyCNN output
through the public ABI. `libedgeflow` stays runtime-free: ExecuTorch headers and archives are private
to the adapter archive.

> Provenance: the nine assignments are this repository's proposed sequencing of the workshop; W3 is
> not an upstream canonical catalogue. The contract they implement is frozen in ADR-0005.

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Adapter Boundary and Contract](A01-adapter-boundary-and-contract.md) | Seam decision, pimpl adapter, error table, ownership order, resolver design | `done` |
| A02 | [ExecuTorch Build and Link Integration](A02-build-and-link-integration.md) | `edgeflow_executorch_adapter` static lib, private ET linkage, portable-ops force-load | `done` |
| A03 | [Model Validation, Program and Method Loading](A03-model-validation-and-loading.md) | Loader → Program → `method_meta`, `TensorSpec` derived from metadata | `done` |
| A04 | [Allocator and MemoryManager Integration](A04-allocators-and-memory-manager.md) | Planned buffers from metadata, 4 MiB + 1 MiB arenas, reverse destruction | `done` |
| A05 | [Tensor Conversion and Input Binding](A05-tensor-binding.md) | `TensorImpl`/`EValue` over the borrowed input, `set_input` | `done` |
| A06 | [Method Execution and Error Mapping](A06-execution-and-error-mapping.md) | `execute()`, `map_et_error`, `StatusError` through `boundary` | `done` |
| A07 | [Output Extraction and Buffer Copy](A07-output-extraction.md) | `get_outputs`, contract validation, owned `Buffer` copy | `done` |
| A08 | [Session Lifecycle and Resource Cleanup](A08-session-lifecycle.md) | RAII member order, 100 lifecycle cycles, no partial state | `done` |
| A09 | [End-to-End Parity and Adapter Conformance](A09-parity-and-conformance.md) | Parity vs `expected.f32`, pure-C11 ABI conformance, four lanes | `done` |

## Files

| Path | Role |
|---|---|
| `core/src/adapter/executorch/executorch_adapter.h/.cpp` | `ExecuTorchAdapter` (pimpl; ET types only in the .cpp) |
| `core/src/adapter/executorch/executorch_error.h/.cpp` | `map_et_error(Error) -> ef_status_t` |
| `core/src/adapter/executorch/register_builtin.h/.cpp` | `.pte`-path resolver installed on `Engine` |
| `core/src/error/status_error.h` | `error::StatusError(ef_status_t, message)` |
| `core/src/error/exception_boundary.h` | catches `StatusError` before `std::exception` |
| `core/src/engine/engine.h/.cpp` | `ExecutorResolver` hook + `set_executor_resolver` fallback |
| `tests/unit/test_executorch_adapter.cpp` | `EdgeFlowExecuTorchAdapterTest` |
| `tests/conformance/test_predictor_executorch_abi.c` + `tests/fixtures/executorch_test_support.cpp` | `EdgeFlowPredictorExecutorchAbiTest` (C11) |
| `docs/decisions/ADR-0005-executorch-adapter.md` | the frozen contract |

## Evidence

- `ctest --test-dir build` → **28 / 28** (4 native + 24 EdgeFlow, including the two new tests)
- `ctest -R EdgeFlow` → **24 / 24** in `build`, `build-release`, `build-sanitize`, `build-tsan`
- `scripts/run_conformance.sh` → **10 / 10** per lane, "Conformance: all lanes green"
- `EdgeFlowPredictorExecutorchAbiTest` prints: `Predictor ExecuTorch ABI conformance passed: real model predict + submit`
- `libedgeflow.dylib`: **21** `_ef_*` exports, **0** executorch symbols, no ET dylib dependency;
  `core/include/edgeflow/` unchanged
- Limit: the ExecuTorch archives are the prebuilt Debug build in every lane and are not instrumented

## Exit criteria

- [x] `ef_predictor_predict` returns the real TinyCNN output through the public C ABI (atol 1e-5 / rtol 1e-4)
- [x] `ef_predictor_submit` → `ef_run_wait` → `ef_run_result` returns it too
- [x] Missing model → `EF_NOT_FOUND`; corrupt / truncated / empty model → non-OK status with message
- [x] No ExecuTorch type in any public header; exported symbol set unchanged
- [x] 100 construct/execute/destroy cycles clean (Debug + ASan/UBSan lanes)
