# M0 gate matrix (W8-A01)

Frozen at W8-A01; reviewed in `docs/m0/final-report.md` (W8-A05). Status vocabulary: **Pass** /
**Fail** / **Unverified** / **Not Applicable** (ADR-0015 D8).

| # | Required M0 claim | Evidence (exact) | Environment | Owner | Status |
|---|---|---|---|---|---|
| G1 | Real compatible model loads, invokes and closes through the agreed public API path | `EdgeFlowM0HostE2eTest` (`tests/conformance/test_m0_e2e_client.c`, C11, public headers only) + `docs/evidence/w8/host-e2e-evidence.json` | host (macOS arm64) | core / adapter | **Pass** |
| G2 | Typed output matches golden reference within declared tolerance (10/10 float32, atol 1e-5, rtol 1e-4; max abs error 2.235e-08) | same packet: `max_abs_error=2.23517418e-08`, `output_matches=1`; sync, async and 100 cycle outputs | host | core / adapter | **Pass** |
| G3 | Structured errors for invalid input, missing/corrupt model, unsupported/unknown cases; no output published | `EdgeFlowM0HostE2eTest` (EF_INVALID_ARGUMENT wrong data_size + wrong rank, EF_NOT_FOUND missing model, corrupt model message), `EdgeFlowNegativeMatrixTest`, `EdgeFlowPredictorExecutorchAbiTest` | host | core / API | **Pass** |
| G4 | W3 adapter conformance (real ExecuTorch adapter behind the C ABI) | `EdgeFlowPredictorExecutorchAbiTest`, `EdgeFlowExecuTorchAdapterTest`; conformance lanes 11/11 × 4 (`docs/evidence/w8/conformance-lanes.log`) | host | adapter | **Pass** |
| G5 | W4 compatibility rejection/selection with reasons | `EdgeFlowCompatibilityRulesTest`, `EdgeFlowCandidateResolutionTest`, `EdgeFlowCompatibilityMatrixTest`, `EdgeFlowExecuTorchCompatibilityIntegrationTest` (report `1.5.0+985c1cec`) | host | compat | **Pass** |
| G6 | W5 accounting, admission and exactly-once release; no pinned/in-flight eviction | `EdgeFlowResourceAccountingTest`, `EdgeFlowResourceBudgetTest`, `EdgeFlowResourceGovernorTest`, `EdgeFlowResourceConcurrencyTest`; sanitizer core lane 31/31 (`docs/evidence/w8/sanitizer-core-lane.log`) | host (+ASan/UBSan lane) | resource | **Pass** |
| G7 | W6 reproducible host matrix and required inventory | `bash scripts/run_host_gates.sh --build-dir build --gate full` → `gate full passed` (inventory 45, `ctest` 45/45) | host | build | **Pass** |
| G8 | Repeated lifecycle without unbounded handle growth | `EdgeFlowM0LifecycleCountersTest`: 100 cycles, engine/predictor/buffer/run active counters equal baseline after every cycle; retired token bytes delta engine=101 predictor=100 buffer=100 run=0 (retained by design) | host | core / API | **Pass** |
| G9 | Cold/warm/load metrics recorded with method and limits | packet: engine_create 0.011 ms, cold_model_load 11.582 ms, cold_inference 107.986 ms, warm mean 106.568 ms (5 runs), backend **unknown** | host | adapter | **Pass** |
| G10 | Mobile bridge/package lifecycle on Android (emulator) | `EdgeFlowInstrumentedTest` **3/3** on Pixel_7 AVD API 37 arm64-v8a (`docs/evidence/w8/android-emulator-pixel7-api37.log`) and **3/3** on Pixel_7_2 AVD API 34 arm64-v8a (`docs/evidence/w8/android-emulator-pixel7-api34.log`) | Android emulator | mobile | **Pass** |
| G11 | Mobile bridge/facade lifecycle on iOS (simulator) | `run-simulator-probe.sh` `Probe.app` on iPhone 18 Pro simulator iOS 27.3: **10/10** checks PASS, `SIMULATOR PROBE OK` (`docs/evidence/w8/ios-simulator-probe.log`) | iOS simulator | mobile | **Pass** |
| G12 | W7 shared contract cases across Kotlin/Swift/TypeScript | `MobileConformanceContractTest` (C01–C16 in all three suites); Kotlin 16/16, Swift 20/20, TS 16/16 (W7 records) | host | mobile | **Pass** |
| G13 | Android real-model end-to-end run (model load + inference through bindings) — **Unverified; waived for M0 by owner (ADR-0017), deferred to M1** | mobile package embeds `EDGEFLOW_STANDALONE_CORE=ON` core (no ExecuTorch); `ef_predictor_create` returns `NOT_FOUND` on emulator by design | Android | mobile | **Unverified** (waived M0) |
| G14 | iOS real-model end-to-end run | RN example app on physical iPhone 18 Pro (iOS 27.0.1): MediaPipe Face Mesh loaded from bundled `facemesh.pte` and invoked through `@edgeflow/react-native` + `EdgeFlowModule.mm` + `libedgeflow_runtime.a` (core + ExecuTorch adapter + resolver) + prebuilt ExecuTorch 1.5.0 iOS runtime; 1405 float32 outputs, `docs/evidence/w8/ios-device-rn-facemesh.{log,png}` | iOS device | mobile | **Pass** (blank-crop input; see limits) |
| G15 | Physical Android device feasibility (M0/P0 requires ≥1 supported device) | no physical Android device attached; emulator logs exist but are not a device claim — **waived for M0 by owner (ADR-0017), deferred to M1** | physical Android | owner | **Unverified** (waived M0) |
| G16 | Physical iOS device feasibility (M0/P0 requires ≥1 supported device) | iPhone 18 Pro (iPhone19,2) iOS 27.0.1, 2026-12-21, `com.harsimranjit.edgeflowfacemesh` Debug dev build; run log + device screenshot in `docs/evidence/w8/ios-device-rn-facemesh.*` | physical iPhone | owner | **Pass** |
| G17 | React Native / Expo development build E2E | iOS dev build produced (`expo prebuild` + plugins, `EdgeFlowModule.mm`, `facemesh.pte` bundled) and run on physical iPhone; Android native module not implemented | RN dev build | mobile | **Pass** (iOS device) / **Unverified** (Android) |
| G18 | Mobile cold/warm/load metrics and backend observation | iPhone 18 Pro `EdgeFlowCameraView` native loop 20.7 fps (~48 ms/frame: capture + Vision + 192×192 crop + EdgeFlow predict + overlay); JS facade loop 499 ms/frame; cold load / backend still unknown | mobile | adapter | **Partial** |

## Mandatory vs supporting

* Mandatory for M0/P0 per the plan: G1, G2, G3, G4, G5, G6, G7, G8, G9, G15, G16.
* Supporting/descriptive: G10–G14, G17, G18 (mobile bridge evidence is required in spirit; the plan's
  mobile feasibility gate explicitly names physical Android and iOS devices, which are G15/G16).
* Any mandatory **Unverified** row ⇒ final recommendation is **No-Go** unless the owner approves a
  written scope exception (ADR-0015 D11).
