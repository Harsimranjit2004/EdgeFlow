# W8-A03 — Mobile end-to-end matrix

Rows are kept separate: host ≠ emulator/simulator ≠ physical device. Bridge evidence is Pass;
real-model mobile E2E and physical-device feasibility are Unverified (see reasons).

| # | Environment | Package / path | Run | Evidence | Status |
|---|---|---|---|---|---|
| 1 | macOS host arm64 | public C ABI (`libedgeflow` + real ExecuTorch adapter) | real TinyCNN load → predict → golden compare → close | `EdgeFlowM0HostE2eTest`, `docs/evidence/w8/host-e2e-evidence.json` | **Pass** (real model) |
| 2 | Android emulator Pixel_7 AVD, API 37 (Android 17), arm64-v8a | `dev.edgeflow.android` AAR (`libedgeflow.so` + `libedgeflow_jni.so`, standalone core) | `connectedDebugAndroidTest`: library load, version/abi, invalid config, unknown model `NOT_FOUND`, idempotent close, local closed rejection, 25 repeated create/error/close cycles | `docs/evidence/w8/android-emulator-pixel7-api37.log` — 3/3 tests | **Pass** (bridge) / **Unverified** (real model) |
| 3 | Android emulator Pixel_7_2 AVD, API 34 (Android 14), arm64-v8a | same AAR | same instrumentation suite | `docs/evidence/w8/android-emulator-pixel7-api34.log` — 3/3 tests | **Pass** (bridge) / **Unverified** (real model) |
| 4 | Android x86_64 emulator | same AAR (x86_64 `.so` packaged) | not run — no x86_64 system image on this arm64 host | ELF verification only (21 `ef_*`, 17 JNI) | **Unverified** |
| 5 | iOS simulator, iPhone 18 Pro, iOS 27.3 runtime, arm64 | static `CEdgeFlow.xcframework` simulator slice + Swift facade | `Probe.app` via `bindings/ios/run-simulator-probe.sh`: 10 checks (library linked, abi/version, invalid config `INVALID_ARGUMENT` + message, engine create, unknown model `NOT_FOUND`, idempotent close, closed-engine local rejection, 25 repeated cycles) | `docs/evidence/w8/ios-simulator-probe.log` — `SIMULATOR PROBE OK` | **Pass** (bridge) / **Unverified** (real model) |
| 6 | Physical Android device | AAR or app sample | not run — no device attached | — | **Unverified** (blocked) |
| 7 | Physical iOS device | Swift package / framework slice | not run — no device attached and no signing identity | — | **Unverified** (blocked) |
| 8 | React Native / Expo development build | `@edgeflow/react-native` + native module target | host tests 16/16 only; no dev build produced (native module target proposed) | W7-A04 records | **Unverified** (dev build) / **Pass** (host facade) |

## Artifact identities observed

| Artifact | sha256 (first 16) | Notes |
|---|---|---|
| `edgeflow-debug.aar` (2957876 bytes) | `8512f5bae8e543b1` | packages `jni/{arm64-v8a,x86_64}/{libedgeflow.so,libedgeflow_jni.so,libc++_shared.so}` |
| `libedgeflow.so` (arm64-v8a) | `7a6a83dda5ff6b2c` | 21 `ef_*` exports |
| `libedgeflow_jni.so` (arm64-v8a) | `b499b84d5fbc2c92` | 17 JNI methods |
| `CEdgeFlow.xcframework/Info.plist` | `ff09b41e3e7032d1` | slices `ios-arm64`, `ios-arm64-simulator`, `macos-arm64`; 21 `ef_*` per slice |

## Why real-model mobile E2E is Unverified

Both mobile packages embed the runtime-independent core configured with `EDGEFLOW_STANDALONE_CORE=ON`
(no ExecuTorch, no PyTorch). `ef_predictor_create` therefore returns `EF_NOT_FOUND` on the emulator and
simulator by design; the W3 ExecuTorch adapter is host-only today. Loading a real model on mobile
requires building the ExecuTorch Android/iOS runtime archives and linking the adapter into the mobile
packages — follow-up work, not claimed here.

## Limits

* Emulator/simulator runs prove package load, JNI/Swift bridge behaviour, lifecycle and structured
  errors. They do not prove device memory/thermal behaviour, backend execution, or OS pressure
  headroom.
* No physical device IDs or device logs exist for this gate; the physical rows stay **Unverified**.
