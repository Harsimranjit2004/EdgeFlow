# M0 final report and Go/No-Go (W8-A05)

**Date:** 2026-12-20, updated 2026-12-21 · **Gate:** M0/P0 integration gate · **Evidence freeze:** ADR-0015
**Gate matrix:** `docs/m0/gate-matrix.md` · **Host packet:** `docs/evidence/w8/host-e2e-evidence.json`
**Recommendation (2026-12-21):** **Go — M0 closed with owner-approved scope exception (ADR-0017).**
Host gates pass; iOS real-model E2E and physical-device feasibility pass on an iPhone 18 Pro
(iOS 27.0.1, live face mesh 20.7 fps); **Android physical-device feasibility (G15) and Android
real-model E2E (G13) remain Unverified and are explicitly waived for M0 by the owner and deferred to
M1** (no Android device attached; standalone-core Android package). No Android device/support claim
may be made from M0 evidence. Original W8 recommendation was No-Go pending device hardware.

## 1. Identity of the evaluated system

| Item | Value |
|---|---|
| Source revision | see `revision.commit` in `docs/evidence/w8/host-e2e-evidence.json` (gate commit; code base `fc4593d` + W8-* commits) |
| Public ABI | EdgeFlow C ABI **v1**, **21** `ef_*` exports (`docs/mobile/abi-inventory.txt`, `MobileAbiInventoryTest` green); no new status code |
| Runtime / adapter | W3 ExecuTorch adapter (ADR-0005); ExecuTorch `985c1ceccc8bb8b6a32294f71aeb5d2f299562f7`, portable kernels, host arm64 |
| Model artifact | `models/tinycnn.pte` 26024 B sha256 `b1b35f7744705562f63964390c928152340fdc41e7d79bbe558fafaf209168c3` |
| Golden input / output | `models/input.f32` sha256 `a675181e…` (12288 B) / `models/expected.f32` sha256 `f1ca64bb…` (40 B, 10 float32) |
| Tolerance | float32, `atol=1e-5`, `rtol=1e-4` (frozen) |
| Mobile packages | Android AAR `edgeflow-debug.aar` sha256 `8512f5bae8e543b1…` (arm64-v8a + x86_64, standalone core); iOS static `CEdgeFlow.xcframework` slices `ios-arm64`, `ios-arm64-simulator`, `macos-arm64` (standalone core); TS facade `@edgeflow/react-native` 0.1.0 |
| Toolchains | Xcode 27.3 / Swift 6.4.4 / iOS SDK 27.3; Gradle 9.6.0 / AGP 9.5.1 / JDK 17 / NDK 27.1.12297006 / SDK CMake 3.22.1; Node 25.8.2 / TypeScript 6.0.3; CMake 4.3.2 host |

## 2. Gate rows (each Pass links to executed evidence)

| Gate | Requirement | Evidence | Status |
|---|---|---|---|
| G1 | Real model loads, invokes, closes through the public API path | `EdgeFlowM0HostE2eTest` (C11, public headers only) + `EdgeFlowFaceMeshE2eTest` (real pretrained MediaPipe Face Mesh, 468 landmarks) + packet | **Pass** |
| G2 | Typed output matches golden within tolerance | 10/10 elements, `max_abs_error = 2.235e-08`; sync + async + 100 cycles | **Pass** |
| G3 | Structured errors for invalid/unsupported inputs/models | wrong `data_size`/rank → `EF_INVALID_ARGUMENT`; missing model → `EF_NOT_FOUND`; corrupt model → error + message, no output published | **Pass** |
| G4 | W3 adapter conformance | `EdgeFlowPredictorExecutorchAbiTest`, `EdgeFlowExecuTorchAdapterTest`, conformance lanes 12/12 × 4 (`docs/evidence/w8/conformance-lanes.log`) | **Pass** |
| G5 | W4 compatibility rejection/selection | `EdgeFlowCompatibilityRulesTest`, `EdgeFlowCandidateResolutionTest`, `EdgeFlowCompatibilityMatrixTest`, `EdgeFlowExecuTorchCompatibilityIntegrationTest` | **Pass** |
| G6 | W5 accounting/admission/release | 4 resource tests; sanitizer core lane 31/31 | **Pass** |
| G7 | W6 reproducible host matrix + inventory | `run_host_gates.sh --gate full` → passed; `ctest` **46 / 46**; inventory 46 | **Pass** |
| G8 | Repeated lifecycle, no unbounded handle growth | `EdgeFlowM0LifecycleCountersTest`: 100 cycles, active engine/predictor/buffer/run counters at baseline each cycle | **Pass** |
| G9 | Cold/warm/load metrics recorded | engine_create 0.011 ms · cold_model_load 11.582 ms · cold_inference 107.986 ms · warm mean 106.568 ms (5 runs) · backend **unknown** | **Pass** |
| G10 | Android emulator bridge lifecycle | Pixel_7 API 37 3/3 and Pixel_7_2 API 34 3/3 (`connectedDebugAndroidTest`, logs in `docs/evidence/w8/`) | **Pass** |
| G11 | iOS simulator bridge lifecycle | `Probe.app` on iPhone 18 Pro simulator iOS 27.3: 10/10 PASS (`SIMULATOR PROBE OK`) | **Pass** |
| G12 | W7 shared contract cases | `MobileConformanceContractTest` 16 cases × 3 suites; Kotlin 16/16, Swift 20/20, TS 16/16 | **Pass** |
| G13 | Android real-model E2E through bindings | mobile package embeds standalone core (no ExecuTorch) → `NOT_FOUND` by design | **Unverified — waived for M0 (ADR-0017), deferred to M1** |
| G14 | iOS real-model E2E through bindings | RN example on iPhone 18 Pro iOS 27.0.1: real MediaPipe Face Mesh via `@edgeflow/react-native` + `EdgeFlowModule.mm` + ExecuTorch 1.5.0 iOS runtime; camera frame presence 0.9998; native live view **20.7 fps, presence 1.000**, mesh aligned on face; `docs/evidence/w8/ios-device-*` | **Pass** |
| G15 | Physical Android device feasibility (mandatory) | no Android device attached (`adb devices` empty) | **Unverified — waived for M0 (ADR-0017), deferred to M1** |
| G16 | Physical iOS device feasibility (mandatory) | iPhone 18 Pro (iPhone19,2) iOS 27.0.1, 2026-12-21; log + screenshot in `docs/evidence/w8/ios-device-rn-facemesh.*` | **Pass** |
| G17 | React Native / Expo development build E2E | iOS dev build with `EdgeFlowModule.mm` ran on physical iPhone; Android native module not implemented | **Pass** (iOS) / **Unverified** (Android) |
| G18 | Mobile metrics / backend observation | iPhone 18 Pro native live loop: **20.7 fps** (~48 ms/frame incl. Vision + crop + EdgeFlow predict; JS bridge loop 499 ms/frame); backend still unknown | **Partial** |

## 3. Metrics summary (host, with limits)

| Metric | Value | Method / limit |
|---|---|---|
| Cold model load | 11.582 ms | `ef_engine_create`+`ef_predictor_create` wall clock, host arm64, CPU-only; includes file read + ExecuTorch program init |
| Cold inference | 107.986 ms | first `ef_predictor_predict`; includes lazy init |
| Warm inference (mean of 5) | 106.568 ms | same process/predictor; variance ±~2 ms observed across runs |
| Engine create | 0.011 ms | `ef_engine_create` only |
| Max absolute output error | 2.235e-08 | vs `models/expected.f32`, float32, atol 1e-5 / rtol 1e-4 |
| Lifecycle cycles | 100/100 | total ~12.8–13.0 s; active handles baseline after every cycle |
| Retired token bytes / 100 cycles | engine 101, predictor 100, buffer 100, run 0 | retained by registry design; linear, bounded per handle |
| Backend | unknown | adapter does not report observed accelerator usage |

Not comparable across devices/builds; do not read these as a performance baseline.

## 4. Open defects, scope decisions and follow-ups

| Item | Owner | Notes |
|---|---|---|
| Physical Android + iOS device smoke (load bridge, engine lifecycle, log capture; real-model E2E after runtime integration) | mobile | **Blocking M0/P0 mobile feasibility** (plan requires ≥1 supported device per platform) |
| ExecuTorch runtime inside Android/iOS packages (real model load/inference on mobile) | mobile + adapter | W7 packages currently standalone core only (`NOT_FOUND`) |
| React Native / Expo development build + native module target (TurboModule/legacy bridge), emulator/simulator then device | mobile | TS facade host-tested 16/16 only |
| Android x86_64 AVD run, 32-bit ABIs | mobile | only arm64 system images on this host; not packaged |
| TSan full-lane re-run and full sanitizer lane incl. prebuilt ET archives | build | ET archives not instrumented (known limit, ADR-0010); TSan 40/40 at W6 close |
| 1,000-process lifecycle stress rerun | build | available on demand (`run_host_gates.sh --gate stress`), not part of this gate run |
| Mobile cold/warm/thermal/memory metrics | adapter + mobile | requires device runs with trustworthy runtime evidence |

## 5. Recommendation

**Go — M0 closed with owner-approved scope exception (ADR-0017).** Update 2026-12-21: G14/G16/G17
**Pass** after the RN example ran the real MediaPipe Face Mesh on a physical iPhone 18 Pro (iOS
27.0.1): camera-capture path presence 0.9998; native live pipeline **20.7 fps**, presence **1.000**,
mesh aligned on the face (`docs/evidence/w8/ios-device-native-live-filter.png`). G18 is **Partial**
(20.7 fps measured; backend unknown, no memory/thermal metrics). Mandatory gate row **G15 (physical
Android)** and **G13 (Android real-model E2E)** stay **Unverified** — the owner waived them for M0
and deferred them to M1 (ADR-0017); they must be closed by Android device evidence before any
Android support claim.

**Host and bridge positions:** all host gates (G1–G9, G12) **Pass** with reproducible evidence
(`ctest` 46/46, conformance 12/12 × 4 lanes, sanitizer core 31/31, evidence packet frozen). Android and
iOS emulator/simulator bridge gates (G10, G11) **Pass**.

**Remaining work carried into M1 (ADR-0017 conditions):** (a) attach a supported physical Android
device, integrate the ExecuTorch mobile runtime into the Android binding/sample and archive device
model load + golden comparison (closes G13, G15); (b) record device cold/warm/memory/thermal metrics
and backend observation (completes G18); (c) no Android physical-device or real-model support claim
until (a) is done. iOS device feasibility is complete for M0 (G14/G16/G17 Pass).

## 6. Artifacts archive

| Artifact | Path |
|---|---|
| Evidence packet (hashes, metrics, counters) | `docs/evidence/w8/host-e2e-evidence.json` |
| Android emulator logs (API 37 / API 34) | `docs/evidence/w8/android-emulator-pixel7-api37.log`, `…-api34.log` |
| iOS simulator probe log | `docs/evidence/w8/ios-simulator-probe.log` |
| Sanitizer core lane log | `docs/evidence/w8/sanitizer-core-lane.log` |
| Conformance lanes log (4 lanes × 11 tests) | `docs/evidence/w8/conformance-lanes.log` |
| Gate matrix / mobile matrix / failure gate | `docs/m0/gate-matrix.md`, `docs/m0/mobile-matrix.md`, `docs/m0/failure-resource-gate.md` |
| Freeze and vocabulary | `docs/decisions/ADR-0015-m0-integration-gate.md` |

Reviewer reproduction: `python3 scripts/run_m0_host_e2e.py`, `ctest --test-dir build`,
`bash scripts/run_host_gates.sh --build-dir build --gate full`, `bash bindings/ios/run-simulator-probe.sh`,
`gradle :edgeflow:connectedDebugAndroidTest` (see `docs/m0/gate-matrix.md` for exact commands).

## Addendum (2026-12-22): Android device rows still Unverified after M1/M2

M1 model management (ADR-0018) and M2 trust/integrity host slice (ADR-0019) are implemented and merged
to `main`. No physical Android device was attached during either milestone, so **G13 (Android
real-model E2E through bindings)** and **G15 (physical Android device feasibility)** remain
**Unverified** and are not re-labelled Pass. The ADR-0017 owner scope exception continues to govern:
no Android physical-device or Android real-model support claim may be made until those rows are
closed by Android device evidence (carry to M3 or whenever hardware is available). M0 host and iOS
evidence in this report remains as frozen; current host suite counts are recorded in `AGENTS.md`
(`ctest` 50/50, ABI inventory 57/57).
