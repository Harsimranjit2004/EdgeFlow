# W3 A09 — End-to-End Parity and Adapter Conformance

**State:** `done`

Prove that the real ExecuTorch model reaches the caller through EdgeFlow's seam and the public C ABI
with the same numbers as the reference fixture.

## Gates

| Test | Kind | What it proves |
|---|---|---|
| `EdgeFlowExecuTorchAdapterTest` | C++ unit (`tests/unit/test_executorch_adapter.cpp`) | specs from metadata; parity against `models/expected.f32` (atol 1e-5 / rtol 1e-4); rebind (`A`, `−A`, `A`); output independence; error statuses; 100 lifecycle cycles |
| `EdgeFlowPredictorExecutorchAbiTest` | C11 conformance (`tests/conformance/test_predictor_executorch_abi.c` + `tests/fixtures/executorch_test_support.cpp`) | `ef_engine_create` → `ef_predictor_create(engine, "<model>.pte")` → `ef_predictor_input_spec` / `output_spec` → `ef_predictor_predict` → `ef_buf_data` parity; `ef_predictor_submit` → `ef_run_wait` → `ef_run_result` parity; missing path → `EF_NOT_FOUND`; corrupt model rejected with a message |

The resolver is installed by the support TU exactly as an embedder would
(`edgeflow::adapter::executorch::register_builtin_resolver()`); the C test itself includes only
`edgeflow/edgeflow.h`.

## Commands

```sh
cmake -S . -B build && cmake --build build
ctest --test-dir build --output-on-failure
./scripts/run_conformance.sh          # build / build-release / build-sanitize / build-tsan
```

## Results (verified)

- `ctest --test-dir build` → **28 / 28** (4 native + 24 EdgeFlow)
- `ctest -R EdgeFlow` → **24 / 24** in all four lanes
- `scripts/run_conformance.sh` → **10 / 10** per lane — "Conformance: all lanes green"
- Adapter test output: `ExecuTorch adapter test passed: load, specs, parity, rebind, errors, lifecycle (100 cycles)`
- Conformance output: `Predictor ExecuTorch ABI conformance passed: real model predict + submit`
- `libedgeflow.dylib`: 21 `ef_*` exports, 0 executorch symbols, no ET dylib; `core/include/edgeflow/` unchanged

## Acceptance criteria

- [x] Real ET model output matches the reference at atol 1e-5 / rtol 1e-4 through both the adapter and the C ABI
- [x] Async path (`submit` / `wait` / `result`) returns the same numbers
- [x] Negative paths verified end to end (missing model, corrupt model, wrong-size input)
- [x] Public headers remain ET-free; exported symbol set unchanged
- [x] All four lanes green

## Limit

Prebuilt ExecuTorch archives are Debug and not instrumented; parity covers TinyCNN's operators only.
W3 closes host acceptance — mobile integration is W7, compatibility resolution is W4.
