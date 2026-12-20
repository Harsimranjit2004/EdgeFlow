# W7 A02 — Android Native Integration

**State:** `done` (physical device unverified)

Thin Kotlin/JNI facade over the approved EdgeFlow C ABI, packaged as an AAR with per-ABI native
libraries. Contract: ADR-0011; decisions and pins: ADR-0012.

## Pins selected (ADR-0012 D1–D6)

| Item | Value |
|---|---|
| Namespace / module | `dev.edgeflow.android` · `bindings/android/edgeflow` |
| SDK | `minSdk 26`, `compileSdk 36` |
| Gradle / AGP | 9.6.0 / 9.5.1 (built-in Kotlin — no `org.jetbrains.kotlin.android` with AGP 9) |
| JDK | 17 |
| NDK / CMake / STL | 27.1.12297006 / SDK 3.22.1 / `c++_shared` |
| ABIs | `arm64-v8a` (device), `x86_64` (emulator); 32-bit ABIs excluded |

## Implementation

1. **Native build** — `bindings/android/build-native.sh` configures EdgeFlow core with
   `EDGEFLOW_STANDALONE_CORE=ON` (no ExecuTorch/PyTorch) + `edgeflow_jni`, then stages
   `libedgeflow.so`, `libedgeflow_jni.so`, `libc++_shared.so` into `jniLibs/<abi>/` (gitignored).
2. **JNI bridge** — `edgeflow_jni.cpp`: 17 methods, each one approved `ef_*` call. Handles are `jlong`
   tokens kept private to the internal bridge; input descriptors come from `ef_predictor_input_spec`;
   outputs are copied from `ef_buf_data` into a `FloatArray` before `ef_buf_release`; size mismatch →
   `EF_RUNTIME_ERROR` without writing out of bounds.
3. **Kotlin facade** — `EdgeFlow`, `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun` (`AutoCloseable`):
   idempotent close calling native destroy/release exactly once; closed owners reject locally with
   `INVALID_HANDLE`; `EdgeFlowResult.Success/Failure` with `EdgeFlowError(status, statusName, message)`;
   `predictAsync`/`predictViaRun` implement submit → wait → result → release on caller-supplied
   `work`/`callback` executors (no hidden scheduler); load failure is reported as `NOT_SUPPORTED` with an
   actionable message before any native call.
4. **Packaging** — Gradle library packages the staged `jniLibs` into the AAR.

## Acceptance criteria

- [x] Wrapper calls only the 21 approved C functions (17 JNI methods, no invented API)
- [x] `ef_status_t` mapped to typed Kotlin result/message without native pointers
- [x] Closeable handle owners; double `close()` releases once; post-close calls rejected locally
- [x] Blocking work documented worker-only; async helpers deliver on the caller's callback executor
- [x] Native package builds for `arm64-v8a` + `x86_64`; AAR inspected (correct `jni/` entries)
- [x] JVM unit tests cover status mapping, wrapper close, stale/closed handle, timeout/cancel/poll,
      executor dispatch, load-error precheck
- [x] Instrumentation test loads packaged library on emulator and exercises engine create/destroy/error
- [x] Device/ABI/SDK matrix recorded; emulator evidence separate from physical device (**unverified**)

## Evidence

- `ctest --test-dir build` → 42 / 42 unchanged (core untouched)
- `build-native.sh` → both ABIs staged; `llvm-nm`: 21 `ef_*` exports in `libedgeflow.so`, 17
  `Java_dev_edgeflow_android_NativeBinding_*` in `libedgeflow_jni.so`; ELF aarch64 / x86-64
- `:edgeflow:testDebugUnitTest` → **16 / 16** (`dev.edgeflow.android.EdgeFlowFacadeTest`)
- `:edgeflow:assembleDebug` → `edgeflow-debug.aar` with `classes.jar`, manifest and both ABIs' `.so`
- `:edgeflow:connectedDebugAndroidTest` on Pixel_7 AVD (API 37, arm64-v8a) → **2 / 2**; re-run on
  Pixel_7_2 AVD (API 34, Android 14, arm64-v8a) → **2 / 2**
- Physical Android device: **unverified** (none attached); ExecuTorch on Android: **unverified**
  (standalone core only in this package)

**Next:** W7-A03 — iOS Native Integration
