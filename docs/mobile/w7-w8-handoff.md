# W7 → W8 handoff (W7-A05)

Status handed to W8 (M0 Integration Gate). W7 owns mobile entry/exit evidence;
W8 owns full end-to-end M0 acceptance.

## Passed (verified on this host, 2026-12-20)

| Check | Evidence |
|---|---|
| Boundary contract frozen | ADR-0011 · 21 approved `ef_*` functions · `MobileAbiInventoryTest` green |
| Host C ABI lifecycle contract | `EdgeFlowMobileBoundaryTest` green (handle close, stale handle, NULL destroy clears error, copies valid after teardown); core `ctest` **42 / 42** before A05 guard (now 43) |
| Android JVM facade suite | **16 / 16** (`dev.edgeflow.android.EdgeFlowFacadeTest`, cases C01–C16) |
| Android native build | NDK build for `arm64-v8a` + `x86_64`; `libedgeflow.so` 21 `ef_*`, `libedgeflow_jni.so` 17 JNI symbols; AAR packages `jni/<abi>/*.so` |
| Android emulator instrumentation | **3 / 3** on Pixel_7 AVD (API 37, arm64-v8a) and **3 / 3** on Pixel_7_2 AVD (API 34, Android 14, arm64-v8a): library load, version/abi, invalid config `INVALID_ARGUMENT` + message, create/close twice, unknown model `NOT_FOUND`, closed engine local `INVALID_HANDLE`, 25 repeated lifecycle cycles |
| iOS framework build | `CEdgeFlow.xcframework` slices `ios-arm64`, `ios-arm64-simulator`, `macos-arm64`; 21 `ef_*` per slice (lipo + nm) |
| iOS Swift facade suite | **20 / 20** (`swift test` on macOS slice: 16 facade cases C01–C16 + 4 real C ABI tests) |
| iOS simulator compile + link | `swiftc -target arm64-apple-ios16.0-simulator` typecheck + link against simulator slice OK |
| iOS simulator runtime | **Probe.app on iPhone 18 Pro simulator (iOS 27.3)**: 10 checks PASS (library linked, abi/version, invalid config `INVALID_ARGUMENT` + message, engine create, unknown model `NOT_FOUND`, idempotent close, closed engine local rejection) — `SIMULATOR PROBE OK` via `bindings/ios/run-simulator-probe.sh` |
| React Native / TypeScript facade suite | **16 / 16** (`npm test`: tsc strict build + `node --test`, cases C01–C16) |
| Shared contract coverage | `MobileConformanceContractTest` (`scripts/check_mobile_conformance.py`): all 16 cases present in Kotlin, Swift and TypeScript suites |
| Public ABI stability | No public header change in W7; 21 `ef_*` exports; no new `ef_status_t` |

## Unverified (listed for W8; do not claim)

| Item | Why | Needed to close |
|---|---|---|
| Physical Android device smoke | No device attached | One supported Android device: install AAR sample, engine create/destroy, package/ABI/OS log |
| Physical iOS device smoke | No device attached; no Apple signing identity used | One supported iOS device: build + run sample, engine create/destroy, OS/device log |
| React Native / Expo development build (Android + iOS) | No RN toolchain/dev build produced; native module target is proposed | Generate TurboModule/legacy native module over the Kotlin/Swift facades, `expo prebuild`, run on emulator/simulator, then device |
| ExecuTorch runtime on mobile | Mobile packages embed standalone core only (`NOT_FOUND` on create) | Integrate the W3 adapter + ExecuTorch Android/iOS runtime archives into the mobile packages; verify model load and backend on device |
| Android x86_64 emulator run | Only ELF verification; run was on arm64 AVD | Boot x86_64 AVD and execute `EdgeFlowInstrumentedTest` |
| 32-bit Android ABIs | Not packaged | Only if a target device requires `armeabi-v7a`/`x86` |
| Background/foreground, low-memory pressure, callback teardown on device | No device | Device instrumentation scenarios per W7-A05 §F.5 |
| Package publication (Maven/CocoaPods/npm) | Artifacts are local/generated | Decide distribution coordinates and signing |

## Blocked

* No physical Android or iOS hardware is available in this environment; device-gated
  claims cannot be produced here and are not inferred from emulator/simulator results.

## W8 entry checklist

- [x] One boundary contract (ADR-0011) and one ABI inventory guard
- [x] Three facades (Kotlin, Swift, TypeScript) over the approved C ABI with C01–C16 green
- [x] Emulator evidence recorded separately from physical-device column
- [x] Version/OS/ABI matrix recorded (`docs/mobile/support-matrix.md`)
- [ ] Physical-device smoke on selected Android + iOS baselines (W8 gate)
