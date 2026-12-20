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
| A03 | iOS Native Integration | Swift facade + C/ObjC bridge, framework layout, simulator/device columns | next |
| A04 | React Native and Expo Facade | Typed TS facade, async promises, teardown, dev builds | planned |
| A05 | Mobile Conformance and Device Validation | Shared contract suite, emulator vs physical device evidence, W8 handoff | planned |

## Files (A01)

| Path | Role |
|---|---|
| `docs/decisions/ADR-0011-mobile-boundary-contract.md` | the boundary contract |
| `docs/mobile/abi-inventory.txt` | the 21 approved `ef_*` functions |
| `scripts/check_public_abi.py` | `MobileAbiInventoryTest`: inventory ↔ `EF_API` headers drift guard |
| `tests/unit/test_mobile_boundary.cpp` | `EdgeFlowMobileBoundaryTest`: host lifecycle contract on the C ABI with the mock executor |
| `bindings/android/` | A02: Gradle library module, JNI bridge (`edgeflow_jni.cpp`), Kotlin facade, `build-native.sh`; ADR-0012 |
| `bindings/ios/`, `bindings/react-native/` | empty placeholders until A03–A04 |

## Evidence (A01–A02, verified 2026-12-20)

- `ctest --test-dir build` → **42 / 42**; gate `full` passed (inventory 42)
- `EdgeFlowMobileBoundaryTest`: `Mobile boundary contract test passed: handles closed once, outputs copied, errors mapped, stale handles rejected`
- `MobileAbiInventoryTest`: `Public ABI inventory OK: 21 approved functions match the headers`
- Standalone core build → **31 / 31** (`gate standalone` passed)
- `libedgeflow.dylib` 21 `ef_*` exports unchanged; `core/include/edgeflow/` untouched
- **A02 Android**: `build-native.sh` → arm64-v8a + x86_64 (`libedgeflow.so` 21 `ef_*`, `libedgeflow_jni.so`
  17 JNI symbols); `:edgeflow:testDebugUnitTest` **16 / 16**; `:edgeflow:assembleDebug` → AAR with
  `classes.jar` + `jni/<abi>/*.so`; `:edgeflow:connectedDebugAndroidTest` on Pixel_7 AVD (API 37,
  arm64-v8a) **2 / 2**; physical Android device **unverified**; ExecuTorch on Android **unverified**
- Toolchain on this host: Gradle 9.6.0, AGP 9.5.1, JDK 17, NDK 27.1.12297006, SDK CMake 3.22.1;
  Xcode 27.3, Swift 6.4.4; no physical Android/iOS device attached

## Exit criteria (W7 overall)

- [ ] Each facade calls only the 21 approved C functions; inventory test stays green
- [ ] Handles have explicit ownership and exactly-once release across language wrappers
- [ ] Blocking work stays off UI/JS threads; completion delivery mechanism recorded per platform
- [ ] Errors map consistently (status code + copied message)
- [ ] Native packages build for selected architectures / versions pinned per platform
- [ ] Emulator/simulator and physical-device evidence kept in separate columns; device smoke on
      selected Android and iOS hardware before any device claim
- [ ] Remaining unsupported/unverified combinations listed and handed to W8
