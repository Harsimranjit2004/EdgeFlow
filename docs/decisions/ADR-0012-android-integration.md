# ADR-0012 — Android native integration (W7-A02)

**Status:** accepted · **Date:** 2026-12-20 · **Scope:** M0 / W7 — Mobile Device Integration
**Assignment:** W7-A02 — Android Native Integration · **Contract:** ADR-0011

## Context

W7-A01 froze the boundary (21 approved `ef_*` functions, closeable handles, copied outputs, worker-only
blocking calls, typed errors). This ADR records the selected Android toolchain and the structure of the
Kotlin/JNI facade in `bindings/android/`, which previously did not exist. No public C header, exported
symbol or status code changes; all policy stays in the EdgeFlow core.

## Decisions

| # | Decision | Value |
|---|---|---|
| D1 | Package / module / artifact | namespace `dev.edgeflow.android`; Gradle module `bindings/android/edgeflow` → `edgeflow-debug.aar` (library) |
| D2 | SDK levels | `minSdk 26`, `compileSdk 36`; `targetSdk` pinned with the app consumer, not by the library |
| D3 | Toolchain | Gradle **9.6.0**, Android Gradle Plugin **9.5.1** (built-in Kotlin — `org.jetbrains.kotlin.android` must not be applied with AGP 9), JDK **17**, Kotlin compiler embedded by AGP |
| D4 | Native toolchain | NDK **27.1.12297006** (r27b), SDK CMake **3.22.1**, `ANDROID_STL=c++_shared`, API level 26, `CMAKE_BUILD_TYPE=Release` |
| D5 | ABIs | `arm64-v8a` (devices) and `x86_64` (emulator on this host). 32-bit ABIs (`armeabi-v7a`, `x86`) are **not** packaged and remain unverified |
| D6 | Packaging | `bindings/android/build-native.sh` builds `libedgeflow.so` + `libedgeflow_jni.so` from an EdgeFlow core configured with `EDGEFLOW_STANDALONE_CORE=ON` (no ExecuTorch / no PyTorch) and stages `libedgeflow.so`, `libedgeflow_jni.so`, `libc++_shared.so` per ABI into `edgeflow/src/main/jniLibs/<abi>/` (gitignored build output). The AAR packages those `jni/` entries. No Maven publishing yet |
| D7 | JNI surface | `NativeBinding` has 17 `external` methods; each maps to one approved `ef_*` call (engine/predictor/run/buffer/status/version). Handles travel as `jlong` opaque tokens inside the internal bridge only — the public Kotlin API never exposes them. No ExecuTorch or EdgeFlow internal type appears in JNI or Kotlin signatures |
| D8 | Input descriptor | `nativePredictorPredict` / `nativeSubmit` build `ef_tensor_desc_t` from `ef_predictor_input_spec` at call time, validate nothing by hand, and let core reject size mismatches with `EF_INVALID_ARGUMENT`; the float array is released right after the call (borrowed for the call only) |
| D9 | Output copy | `ef_buf_data` bytes are copied into the caller-allocated `FloatArray` via `SetFloatArrayRegion` and the `ef_buf_t` is released in the same JNI call; a size mismatch returns `EF_RUNTIME_ERROR` without touching the array |
| D10 | Error mapping | Native methods return an `int` status (or write it into an `outStatus` `IntArray` when a handle is returned). Kotlin maps status → `EdgeFlowResult.Failure(EdgeFlowError(status, ef_status_string, ef_last_error_message))`, reading the message immediately on the same thread |
| D11 | Kotlin facade | `EdgeFlow` (abiVersion/version/loadError/isAvailable/engine), `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun` — `AutoCloseable`, close is idempotent and calls the native destroy/release exactly once; after close, methods reject locally with `INVALID_HANDLE` (`"<owner> is closed"`) without calling native code; no finalizer-based cleanup |
| D12 | Threading | Blocking calls (`createPredictor`, `warm`, `predict`, `predictViaRun`, `wait`) are synchronous on the calling thread and documented as worker-only; async helpers (`createPredictorAsync`, `warmAsync`, `predictAsync`) take a caller-supplied `work` executor and a caller-supplied `callback` executor — the facade never creates a scheduler or posts to the main looper itself |
| D13 | Async pipeline | `predictAsync` / `predictViaRun` use `ef_predictor_submit` → `ef_run_wait` (on the worker) → `ef_run_result` → copy → `ef_run_release` (via `use`), with `DEFAULT_TIMEOUT_MS = 30_000` |
| D14 | Load failure | `NativeBinding.ensureLoaded()` catches `UnsatisfiedLinkError` and returns an actionable message naming the expected `.so` files and ABIs; `EdgeFlow.engine()` / `createPredictor()` return `Failure(NOT_SUPPORTED, message)` before any native call |
| D15 | Host CI split | The Android build (Gradle + NDK) is **not** part of the core host gates; it is a separate toolchain verified locally/manually and recorded here. `ctest` remains core-only |

## W2 gap review

The standalone core registers no executor for any model name, so on a device/emulator
`ef_predictor_create` returns `EF_NOT_FOUND` — the real JNI error path is testable without a runtime.
Model load/run on Android through the ExecuTorch adapter is **not** part of W7-A02 (standalone core
only) and is recorded as unverified for mobile; the W3 host adapter remains the runtime evidence.

## Files

| Path | Role |
|---|---|
| `bindings/android/build-native.sh` | NDK build of core + JNI lib per ABI → `jniLibs/` |
| `bindings/android/edgeflow/src/main/cpp/CMakeLists.txt` | standalone core + `edgeflow_jni` shared library |
| `bindings/android/edgeflow/src/main/cpp/edgeflow_jni.cpp` | 17 JNI methods over the C ABI |
| `bindings/android/edgeflow/src/main/java/dev/edgeflow/android/NativeBinding.kt` | JNI declarations + internal bridge interface/impl |
| `bindings/android/edgeflow/src/main/java/dev/edgeflow/android/EdgeFlow.kt` | public Kotlin facade |
| `bindings/android/edgeflow/src/test/java/dev/edgeflow/android/EdgeFlowFacadeTest.kt` | 16 JVM unit tests with a scripted bridge |
| `bindings/android/edgeflow/src/androidTest/java/dev/edgeflow/android/EdgeFlowInstrumentedTest.kt` | 2 instrumentation tests over real JNI |
| `bindings/android/{settings,build}.gradle.kts`, `gradle.properties` | Gradle root (pins in D2–D3) |

## Evidence (device / ABI / SDK matrix)

| Check | Result |
|---|---|
| Native ELF arm64-v8a (`llvm-nm`) | `libedgeflow.so` 21 `ef_*` exports; `libedgeflow_jni.so` 17 `Java_dev_edgeflow_android_NativeBinding_*` exports; ELF aarch64 |
| Native ELF x86_64 (`llvm-nm`) | same 21 + 17 exports; ELF x86-64 |
| JVM unit tests (`:edgeflow:testDebugUnitTest`) | **16 / 16** passed (scripted bridge: close idempotence, closed-owner local rejection, status/message mapping, spec parsing, predict copy, submit/wait/result/release, timeout/cancel/poll states, executor dispatch, load-error precheck) |
| AAR contents (`assembleDebug`) | `classes.jar`, `AndroidManifest.xml`, `jni/{arm64-v8a,x86_64}/{libedgeflow.so,libedgeflow_jni.so,libc++_shared.so}` |
| Emulator instrumentation (`Pixel_7` AVD, API 37, arm64-v8a, `connectedDebugAndroidTest`) | **3 / 3** passed: library loads, ABI/version readable, invalid config → `INVALID_ARGUMENT` with message, valid create/close twice, unknown model → `NOT_FOUND`, closed engine → local `INVALID_HANDLE` |
| Physical Android device | **unverified** — none attached |
| ExecuTorch runtime on Android | **unverified** — standalone core only (W3 host adapter is the runtime evidence) |

## Unresolved / proposed until later

Maven/AAR publication coordinates, ProGuard consumer rules beyond the empty placeholder, 32-bit ABIs,
instrumentation CI runner, physical-device smoke (W7-A05), iOS (W7-A03), React Native (W7-A04).
