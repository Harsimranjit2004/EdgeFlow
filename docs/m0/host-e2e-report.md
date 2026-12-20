# W8-A02 — Host end-to-end model run (evidence packet)

Generated from `scripts/run_m0_host_e2e.py`; raw machine-readable packet:
`docs/evidence/w8/host-e2e-evidence.json` (schema `edgeflow-m0-host-e2e-v1`).

## Identity

| Item | Value |
|---|---|
| Client | `tests/conformance/test_m0_e2e_client.c` (C11, includes only `core/include/edgeflow/*.h`) |
| Path | `ef_engine_create` → `ef_predictor_create("<models/tinycnn.pte>")` → specs → `ef_predictor_predict` / `ef_predictor_submit`+`ef_run_wait`+`ef_run_result` → `ef_buf_data` copy → `ef_buf_release` → `ef_predictor_destroy` → `ef_engine_destroy` |
| Adapter | real ExecuTorch adapter (W3, ADR-0005) via model-path resolver installed by the test support TU |
| Model | `models/tinycnn.pte`, 26024 bytes, sha256 `b1b35f7744705562f63964390c928152340fdc41e7d79bbe558fafaf209168c3` |
| Input / golden | `models/input.f32` sha256 `a675181e…` / `models/expected.f32` sha256 `f1ca64bb…` (40 bytes, 10 float32) |
| Tolerance | `atol=1e-5`, `rtol=1e-4` (frozen, ADR-0015 D4) |
| Runtime | ExecuTorch `985c1cec` portable kernels, host arm64; backend reported **unknown** |
| Harness | `ctest` test `EdgeFlowM0HostE2eTest` (in required inventory) + `EdgeFlowM0LifecycleCountersTest` |

## Results (this gate run)

| Metric | Value |
|---|---|
| Output matches golden | yes — all 10 elements; `max_abs_error = 2.23517418e-08` |
| Sync predicate / async submit-wait-result / all 100 cycle outputs | within tolerance |
| Engine create | 0.011 ms |
| Cold model load (`ef_predictor_create`) | 11.582 ms |
| Cold inference (`ef_predictor_predict`, first) | 107.986 ms |
| Warm inference mean (5 runs) | 106.568 ms |
| Repeated lifecycle cycles | 100 / 100 completed (create → load → predict → copy → release → destroy) |
| Handle counters (`EdgeFlowM0LifecycleCountersTest`) | active engine/predictor/buffer/run counters return to baseline after every cycle; retired token bytes delta engine=101 predictor=100 buffer=100 run=0 (tokens retained by design) |

## Structured error checks exercised

| Case | Expected | Observed |
|---|---|---|
| Wrong input `data_size` (4 instead of 12288) | `EF_INVALID_ARGUMENT`, no output buffer | yes |
| Wrong input rank/shape (`[1,10]`) | `EF_INVALID_ARGUMENT`, no output buffer | yes |
| Missing model path | `EF_NOT_FOUND`, no predictor handle | yes |
| Corrupt `.pte` (256 garbage bytes) | non-OK status, no predictor handle, non-empty message | yes |

## Method and limits

* Timings are single-process wall-clock numbers on this host (Apple clang `-O` build, portable
  kernels, CPU only); warm mean includes runtime/dispatcher variance and is not a benchmark claim.
* "No unbounded growth" is evidenced by counted live handles, not RSS.
* Backend is `unknown`: the adapter does not expose observed accelerator usage.
* Standalone runner parity (`TinyCNNNumericalParity`, 5/5 pairs) remains supporting baseline evidence,
  not the public-path proof — the public-path proof is `EdgeFlowM0HostE2eTest`.
