# W8-A04 — Failure, resource and lifecycle gate

Scenario matrix with executed evidence. Every row maps to an existing or W8-added CTest entry; the
sanitizer lane is `build-sanitize` (ASan+UBSan combined) over the 31 core tests
(`docs/evidence/w8/sanitizer-core-lane.log`, 31/31). Coverage limit: the prebuilt ExecuTorch archives
are **not** instrumented, so sanitizer results cover EdgeFlow code only (ADR-0010).

| # | Failure / cleanup boundary | What is exercised | Evidence | Status |
|---|---|---|---|---|
| 1 | Model validation | tensor metadata/shape/dtype checks, hostile sizes without reading `data` | `EdgeFlowTensorValidationTest`, `EdgeFlowTensorSpecTest`, `EdgeFlowDtypeTest`, `EdgeFlowNegativeMatrixTest` | **Pass** |
| 2 | Model requirement extraction | missing/unknown requirement fields stay Unknown, never supported | `EdgeFlowModelRequirementsTest` | **Pass** |
| 3 | Compatibility rejection / selection | incompatible dtype/feature, unknown evidence fail-closed, ranked candidates with reasons | `EdgeFlowCompatibilityRulesTest`, `EdgeFlowCandidateResolutionTest`, `EdgeFlowCompatibilityMatrixTest` | **Pass** |
| 4 | Admission rejection / budget | budget, headroom, reservation refusal, rejection reasons | `EdgeFlowResourceBudgetTest`, `EdgeFlowResourceGovernorTest` | **Pass** |
| 5 | Runtime load failure (corrupt/missing model) | real adapter rejects corrupt `.pte` and missing path with structured status + message, no predictor published | `EdgeFlowM0HostE2eTest`, `EdgeFlowPredictorExecutorchAbiTest`, `EdgeFlowExecuTorchAdapterTest` | **Pass** |
| 6 | Input binding failure | wrong `data_size`, wrong rank, null descriptor, hostile metadata | `EdgeFlowM0HostE2eTest`, `EdgeFlowNegativeMatrixTest`, `EdgeFlowTensorValidationTest` | **Pass** |
| 7 | Execution failure | runtime error path maps to `EF_RUNTIME_ERROR`/failure status, run state failed, no partial output | `EdgeFlowExecuTorchAdapterTest`, `EdgeFlowRunUnitTest`, `EdgeFlowPredictorUnitTest` | **Pass** |
| 8 | Output allocation / copy failure | buffer ownership, view size checks, no overrun; failed calls publish nothing | `EdgeFlowBufferUnitTest`, `EdgeFlowBufferAbiTest`, `EdgeFlowM0HostE2eTest`, `EdgeFlowMobileBoundaryTest` | **Pass** |
| 9 | Cancellation / close / stale handles | `ef_run_cancel` semantics, idempotent destroy, stale token `EF_INVALID_HANDLE` (never dereferenced), NULL destroy clears last error | `EdgeFlowRunAbiTest`, `EdgeFlowNegativeMatrixTest`, `EdgeFlowMobileBoundaryTest` | **Pass** |
| 10 | Double release / handle table | release once, token retirement, handle table bookkeeping | `EdgeFlowHandleRegistryUnitTest`, `EdgeFlowHandleTableTest`, `EdgeFlowBufferAbiTest` | **Pass** |
| 11 | Reserved units / pinned / in-flight eviction | eviction recommendations exclude pinned/in-flight; exactly-once release | `EdgeFlowResourceGovernorTest`, `EdgeFlowResourceAccountingTest` | **Pass** |
| 12 | Concurrency: reserve/release, churn, pressure, pinned | concurrent accounting and admission; TSan lane recorded at W5/W6 | `EdgeFlowResourceConcurrencyTest` (TSan lane: 35/35 EdgeFlow at W6 close; sanitizer core lane 31/31 this gate) | **Pass** |
| 13 | Repeated lifecycle (in-process) | 100 create→load→predict→release→close cycles; active engine/predictor/buffer/run counters return to baseline every cycle; failure path leaks nothing | `EdgeFlowM0LifecycleCountersTest` | **Pass** |
| 14 | Repeated lifecycle (fresh processes) | native lifecycle smoke across processes (W1/W6) | `NativeLifecycleSmoke` (ctest), 1,000-process stress on demand (`run_host_gates.sh --gate stress`, not run this gate) | **Pass** (recorded) / stress not rerun |
| 15 | Teardown / pending callbacks | C ABI has no callback API (ADR-0011 D7); run cancel/wait/release semantics | `EdgeFlowRunUnitTest`, `EdgeFlowRunAbiTest` | **Pass** (documented semantics only) |
| 16 | Mobile bridge failure paths | invalid config → `INVALID_ARGUMENT`, unknown model → `NOT_FOUND`, closed owner local rejection, 25 repeated cycles | Android instrumentation 3/3 × 2 AVDs; iOS simulator probe 10/10 | **Pass** (bridge) |
| 17 | Mobile app background/foreground, OS termination | not exercised; no device; standalone core only | — | **Unverified** |

## Notes and limits

* Accounting envelope is not an RSS cap (ADR-0009); no RSS-based growth claim is made. All growth
  statements use counted handles (`active_*_count`) and retired token bytes.
* Retired handle tokens are retained for the process lifetime by design (W2 registry); the counters
  test records their linear per-cycle byte growth instead of claiming zero growth.
* Sanitizer lane verifies EdgeFlow core code under ASan+UBSan; ExecuTorch archives are prebuilt and
  uninstrumented. TSan full-lane re-run for W8 was not repeated; W6 TSan lane 40/40 remains the
  recorded concurrency evidence, plus fresh resource concurrency test in the sanitizer core lane.
* `EF_TIMEOUT`, `EF_CANCELLED`, `EF_RESOURCE_EXHAUSTED` paths are covered by unit/ABI tests listed
  above; no new failure mode was observed in the composed public path.
