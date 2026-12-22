# Mobile support matrix (W7-A05)

Support means "exercised with evidence in this repository on 2026-12-20". Host
contract tests never substitute for mobile compile/link; emulator or simulator
runs never substitute for physical-device memory, thermal or backend behaviour.

## Platform matrix

| Platform | App architecture | OS / SDK | CPU arch | Native runtime package | Host contract | Simulator / emulator | Physical device |
|---|---|---|---|---|---|---|---|
| Android — Kotlin/JNI (`bindings/android`) | `dev.edgeflow.android` AAR (library 0.1.0) | minSdk 26 · compileSdk 36 · AVDs API 37 and API 34 | arm64-v8a | `libedgeflow.so` + `libedgeflow_jni.so` + `libc++_shared.so`; EdgeFlow core standalone (no ExecuTorch) | **16 / 16** JVM unit tests (`EdgeFlowFacadeTest`, cases C01–C16) | **3 / 3** instrumentation on Pixel_7 AVD (API 37) **and 3 / 3** on Pixel_7_2 AVD (API 34); both arm64-v8a (W8 adds 25-cycle repeated lifecycle) | **unverified** |
| Android — x86_64 emulator ABI | same AAR | minSdk 26 | x86_64 | packaged in AAR (ELF verified: 21 `ef_*`, 17 JNI) | same JVM suite | **unverified** run (ELF only; no x86_64 system image on this arm64 host) | n/a |
| iOS — Swift (`bindings/ios`) | SwiftPM package `EdgeFlow` + static `CEdgeFlow.xcframework` | iOS 16.0 deployment · iOS SDK 27.3 · Xcode 27.3 · simulator runtime iOS 27.3 | arm64 (device), arm64 (simulator), arm64 (macOS host) | EdgeFlow core standalone static slice (no ExecuTorch) | **20 / 20** (`swift test`: 16 facade + 4 real C ABI) | **runtime verified**: `Probe.app` on iPhone 18 Pro simulator (iOS 27.3) — 10 checks PASS, `SIMULATOR PROBE OK` (`bindings/ios/run-simulator-probe.sh`) | **unverified** |
| React Native / Expo (`bindings/react-native`) | TypeScript facade `@edgeflow/react-native` 0.1.0; native module contract async-only | Node 25.8.2 host · TypeScript 6.0.3 · peer `react-native >= 0.76` | n/a (JS) | none yet (native module target proposed) | **16 / 16** host tests (`edgeflow.test.ts`, cases C01–C16) | dev build / emulator **unverified** | **unverified** |

## Version pins (proposed until a device build pins them further)

| Component | Pin |
|---|---|
| Android toolchain | Gradle 9.6.0 · AGP 9.5.1 (built-in Kotlin) · JDK 17 · NDK 27.1.12297006 · SDK CMake 3.22.1 · `ANDROID_STL=c++_shared` |
| iOS toolchain | Xcode 27.3 · Swift 6.4.4 (Swift 5 language mode) · iOS SDK 27.3 · CMake 4.3.2 |
| RN / TS | Node 25.8.2 · TypeScript 6.0.3 · `@types/node` 26.6.12 · `react-native >= 0.76` peer (optional) |
| ABI | EdgeFlow C ABI v1, 21 approved `ef_*` functions (`docs/mobile/abi-inventory.txt`) |
| Core in mobile packages | `EDGEFLOW_STANDALONE_CORE=ON`, `EDGEFLOW_CORE_LIBRARY_TYPE=STATIC` (iOS) / Android static-in-.so default |

## Not supported / not claimed in W7

* **Physical devices** (Android or iOS) — none attached; no thermal, memory-pressure,
  NPU/GPU or backend claim is made.
* **ExecuTorch runtime on mobile** — the mobile packages embed the standalone core
  only; `ef_predictor_create` returns `NOT_FOUND` on device/emulator by design. The
  W3 host adapter remains the runtime evidence.
* **Expo Go** — cannot load arbitrary custom native modules; development build required.
* **32-bit Android ABIs** (`armeabi-v7a`, `x86`) — not packaged, unverified.
* **Android x86_64 emulator run** — ELF verified; only arm64-v8a AVDs exist/runnable on this host.
* **React Native / Expo development build** — host tests pass; no dev build produced.
* **Maven / CocoaPods / npm publication** — artifacts are local (AAR, generated
  xcframework, private TS package).

## M14 SDK v2 update (2026-12-22, ADR-0028)
* SDK surface 2.0.0 (`edgeflow.sdk.surface.v2`); C ABI v1 remains **151** additive exports (was 21 in W7).
* Android: JVM tests pass incl. M14 SDK tests; AAR assembled; arm64/x86_64 core ELF export 151 `ef_*` (rebuilt via NDK 27.1.12297006). Physical device **Unverified**.
* iOS: Swift host tests 22/22; xcframework rebuilt (macos-arm64, ios-arm64-simulator, ios-arm64) with 151 symbols each. Physical device/M14 simulator **Unverified**.
* React Native: 19/19 host tests; npm pack tarball produced; SDK info/capability report + additive status names. Expo dev build/native module/device **Unverified**.
* M1–M10 language facade methods are **gated** in SDK v2; only M0 workflow is exposed in callable facades. Website `developer-website/` (18 pages) and CLI `edgeflow_cli` shipped host-verified.
