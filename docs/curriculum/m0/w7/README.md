# W7 — Mobile Device Integration

**State:** `in progress` · **Milestone:** M0 · **Assignments:** A01–A05

W7 brings the frozen C ABI to Android, iOS and React Native through thin facades: opaque handles owned
by closeable wrappers, copied inputs/outputs, blocking work off UI/JS threads, typed error mapping and a
fixed shutdown order. Business/runtime policy stays in the shared core; bindings only translate values
and platform lifetimes. Host/emulator evidence never counts as physical-device validation.

> Provenance: the five assignments are this repository's proposed sequencing of the workshop; W7 is not
> an upstream canonical catalogue. Contract: ADR-0011 (A01).

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Cross-Platform Boundary and Lifecycle](A01-boundary-and-lifecycle.md) | ADR-0011: 21-function ABI inventory, handle/output ownership, threads, error mapping, shutdown; ABI inventory + host boundary tests | `done` |
| A02 | [Android Native Integration](A02-android-integration.md) | Kotlin/JNI facade over the C ABI, NDK build for arm64-v8a + x86_64, AAR packaging, JVM + emulator tests | `done` (device unverified) |
| A03 | [iOS Native Integration](A03-ios-integration.md) | Swift facade + static `CEdgeFlow.xcframework` (iOS device/simulator + macOS host), 20 Swift tests, simulator probe | `done` (physical device unverified) |
| A04 | [React Native and Expo Facade](A04-react-native-facade.md) | Typed async-only TS facade over a TurboModule-spec native module contract, 16 host tests | `done` (RN dev build unverified) |
| A05 | [Mobile Conformance and Device Validation](A05-conformance-and-device-validation.md) | C01–C16 shared contract cases across Kotlin/Swift/TS, `MobileConformanceContractTest`, support matrix, W8 handoff | `done` (physical-device smoke unverified) |

## Files (A01)

| Path | Role |
|---|---|
| `docs/decisions/ADR-0011-mobile-boundary-contract.md` | the boundary contract |
| `docs/mobile/abi-inventory.txt` | the 21 approved `ef_*` functions |
| `scripts/check_public_abi.py` | `MobileAbiInventoryTest`: inventory ↔ `EF_API` headers drift guard |
| `tests/unit/test_mobile_boundary.cpp` | `EdgeFlowMobileBoundaryTest`: host lifecycle contract on the C ABI with the mock executor |
| `bindings/android/` | A02: Gradle library module, JNI bridge (`edgeflow_jni.cpp`), Kotlin facade, `build-native.sh`; ADR-0012 |
| `bindings/ios/` | A03: Swift package, `build-frameworks.sh` (xcframework), `EdgeFlow.swift`, XCTest suites; ADR-0013 |
| `bindings/react-native/` | A04: typed TS facade (`src/`), host tests, lockfile, README; ADR-0014 |
| `docs/mobile/` | A01 inventory, A05 conformance cases, support matrix, W7→W8 handoff |
| `scripts/check_mobile_conformance.py` | `MobileConformanceContractTest`: C01–C16 present in Kotlin/Swift/TS

## Evidence (A01–A05, verified 2026-12-20)

- `ctest --test-dir build` → **43 / 43**; gate `full` passed (inventory 43)
- `EdgeFlowMobileBoundaryTest`: `Mobile boundary contract test passed: handles closed once, outputs copied, errors mapped, stale handles rejected`
- `MobileAbiInventoryTest`: `Public ABI inventory OK: 21 approved functions match the headers`
- Standalone core build → **31 / 31** (`gate standalone` passed)
- `libedgeflow.dylib` 21 `ef_*` exports unchanged; `core/include/edgeflow/` untouched
- **A02 Android**: `build-native.sh` → arm64-v8a + x86_64 (`libedgeflow.so` 21 `ef_*`, `libedgeflow_jni.so`
  17 JNI symbols); `:edgeflow:testDebugUnitTest` **16 / 16**; `:edgeflow:assembleDebug` → AAR with
  `classes.jar` + `jni/<abi>/*.so`; `:edgeflow:connectedDebugAndroidTest` **3 / 3** on Pixel_7 AVD
  (API 37, arm64-v8a) **and 3 / 3** on Pixel_7_2 AVD (API 34 / Android 14, arm64-v8a); physical
  Android device **unverified**; ExecuTorch on Android **unverified**
- Toolchain on this host: Gradle 9.6.0, AGP 9.5.1, JDK 17, NDK 27.1.12297006, SDK CMake 3.22.1;
  Xcode 27.3, Swift 6.4.4, iOS SDK 27.3, CMake 4.3.2; Node 25.8.2, TypeScript 6.0.3;
  no physical Android/iOS device attached
- **A03 iOS**: `build-frameworks.sh` → `CEdgeFlow.xcframework` (`ios-arm64`, `ios-arm64-simulator`,
  `macos-arm64`; 21 `ef_*` per slice); `swift test` **20 / 20** (16 facade + 4 real C ABI);
  simulator slice typecheck + link OK; `run-simulator-probe.sh` → `Probe.app` on iPhone 18 Pro
  simulator (iOS 27.3) **10 / 10 PASS**, `SIMULATOR PROBE OK`; physical iOS device **unverified**
- **A04 React Native**: `npm test` **16 / 16** (tsc strict build + `node --test`); RN/Expo
  development build and device runs **unverified**
- **A05 conformance**: `MobileConformanceContractTest` → 16 cases present in Kotlin, Swift and
  TypeScript suites; `ctest` **43 / 43**; `docs/mobile/{conformance-cases,support-matrix,w7-w8-handoff}.md`;
  physical-device smoke **unverified** and listed for W8

## Exit criteria (W7 overall)

- [x] Each facade calls only the 21 approved C functions; inventory test stays green
- [x] Handles have explicit ownership and exactly-once release across language wrappers
- [x] Blocking work stays off UI/JS threads; completion delivery mechanism recorded per platform
- [x] Errors map consistently (status code + copied message)
- [x] Native packages build for selected architectures / versions pinned per platform
- [x] Emulator/simulator and physical-device evidence kept in separate columns; shared contract
      cases C01–C16 green in Kotlin, Swift and TypeScript suites; iOS simulator runtime probe PASS;
      Android instrumentation 3/3 on API 37 and API 34 AVDs
- [ ] Device smoke on selected Android and iOS hardware before any device claim — **unverified**
      (no hardware attached; listed in `docs/mobile/w7-w8-handoff.md` for W8)
- [x] Remaining unsupported/unverified combinations listed and handed to W8
