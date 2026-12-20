# W4 A06 — Resolver Conformance and Regression

**State:** `done`

Prove compatibility outcomes across a reusable matrix and guard against capability drift, including
against the real ExecuTorch adapter metadata.

## Gates

| Test | Kind | What it proves |
|---|---|---|
| `EdgeFlowCompatibilityMatrixTest` | C++ unit (`tests/unit/test_compatibility_matrix.cpp`) | 16-row requirement-to-test matrix (format, version, operators, dtypes, device features, `operators_known`, multi-failure worked example); `Unknown` never passes; explicit false rejects; all 24 candidate permutations produce identical ordering (priority 5: `alpha`, `charlie`; priority 1: `bravo`, `delta`); no-match diagnostics name requirement + candidate fact; TinyCNN metadata resolves against the real A02 report without execution; prints `capability snapshot: 1.5.0+985c1cec` |
| `EdgeFlowExecuTorchCompatibilityIntegrationTest` | C++ integration (`tests/unit/test_executorch_compat_integration.cpp`) | reads `models/tinycnn.pte` metadata through `ExecuTorchAdapter`, extracts requirements, compares specs via `tensor_specs_match`, resolves to the `executorch` candidate; an operator requirement (`aten::convolution`) is rejected `Unknown` with its reason; never executes the model |

## Commands

```sh
cmake --build build && ctest --test-dir build --output-on-failure     # 35 / 35
ctest --test-dir build -R EdgeFlow                                    # 31 / 31
./build/edgeflow_compat_matrix_test
./scripts/run_conformance.sh                                          # unchanged 10 / 10 per lane
```

## Results (verified)

- `ctest --test-dir build` → **35 / 35** (4 native + 31 EdgeFlow)
- `ctest -R EdgeFlow` → **31 / 31** in `build`, `build-release`, `build-sanitize`, `build-tsan`
- Matrix output: `capability snapshot: 1.5.0+985c1cec` then
  `Compatibility matrix test passed: 16 rows, permutation stability (24 orders), no-match diagnostics, TinyCNN vs real report`
- Integration output: `ExecuTorch compatibility integration passed: real model metadata resolves to executorch (report 1.5.0+985c1cec)`
- Capability provider and matrix target built **without ExecuTorch include dirs**
- `libedgeflow.dylib`: 21 `ef_*` exports, 0 ExecuTorch symbols; `core/include/edgeflow/` unchanged

## Acceptance criteria

- [x] Matrix rows assert both decision and reason list; every positive has a negative partner
- [x] Permutation and repeated runs deterministic; no match leaves diagnostics
- [x] TinyCNN metadata compatibility separated from executing the model (W3 parity remains the gate)
- [x] Capability snapshot/report version recorded in test output
- [x] Remaining gaps listed: operator inventory unknown; gpu/npu/dsp unknown; shape constraints
      requirement-side only; real device facts need a caller profile (host profile used here)

## Limit

Device-dependent validation remains a target-device gate: W4 runs on the host with a caller-supplied
`DeviceProfile` and makes no hardware-probe claim.
