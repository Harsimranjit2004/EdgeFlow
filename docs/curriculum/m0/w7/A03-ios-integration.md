# W7 A03 — iOS Native Integration

**State:** `done` (simulator runtime verified; physical device unverified)

Swift package exposing the approved EdgeFlow C ABI through a static `CEdgeFlow.xcframework` and a thin
Swift facade. Contract: ADR-0011; decisions and pins: ADR-0013.

## Pins selected (ADR-0013 D1–D5)

| Item | Value |
|---|---|
| Distribution | SwiftPM package `EdgeFlow` (`bindings/ios/Package.swift`), binary target `CEdgeFlow` → `Artifacts/CEdgeFlow.xcframework` (generated, gitignored) |
| Targets | iOS 16.0 · macOS 13.0 (host test slice) |
| Toolchain | Xcode 27.3 · Swift 6.4.4 (Swift 5 mode) · iOS SDK 27.3 · CMake 4.3.2 |
| Slices | `ios-arm64`, `ios-arm64-simulator`, `macos-arm64`; core built `EDGEFLOW_STANDALONE_CORE=ON`, `EDGEFLOW_CORE_LIBRARY_TYPE=STATIC` |

## Implementation

1. **Core build option** — `core/CMakeLists.txt` gained `EDGEFLOW_CORE_LIBRARY_TYPE` (default `SHARED`
   so host lanes are unchanged; `STATIC` for embedding).
2. **Framework builder** — `bindings/ios/build-frameworks.sh` builds the three slices, assembles
   `CEdgeFlow.framework` (headers + generated umbrella + `Modules/module.modulemap` + static archive) and
   runs `xcodebuild -create-xcframework`.
3. **C bridge (Swift)** — `CAbiBridge` calls only the 21 approved functions; inputs are call-scoped
   array pointers, outputs are copied from `ef_buf_data` before `ef_buf_release`, size mismatch →
   `EF_RUNTIME_ERROR`; no ExecuTorch or internal EdgeFlow type appears.
4. **Swift facade** — `EdgeFlow`, `EdgeFlowResult<T>`, `TensorSpec`, `RunState`, and closeable
   `EdgeFlowEngine`/`EdgeFlowPredictor`/`EdgeFlowRun`; `close()` idempotent (native destroy/release
   once, `NSLock`-guarded); closed owners reject locally with `INVALID_HANDLE`; async helpers take
   caller-supplied `workQueue` + `completionQueue` (`DispatchQueue`); `predictViaRun` = submit → wait →
   result → release.

## Acceptance criteria

- [x] Wrapper calls only approved C ABI declarations (no invented API)
- [x] Handle/output ownership explicit; outputs copied into Swift arrays before release
- [x] Blocking methods documented worker-only; async helpers deliver on the caller's queue
- [x] Status/message mapping via `ef_status_string` + `ef_last_error_message` read immediately
- [x] Framework builds for iOS simulator (arm64), iOS device (arm64) and macOS host (arm64)
- [x] Package integration sample / host tests use public headers only (`import CEdgeFlow`)
- [x] Matrix recorded; simulator runtime verified; physical device marked **unverified**
- [ ] Physical-device smoke — pending W7-A05 (no device attached)

## Evidence

- `bash bindings/ios/build-frameworks.sh` → `Artifacts/CEdgeFlow.xcframework` with `ios-arm64`,
  `ios-arm64-simulator`, `macos-arm64`; each slice `lipo` arm64, `nm` shows 21 `ef_*` symbols
- `swift test` (macOS arm64 host) → **20 / 20**: `EdgeFlowFacadeTests` 16/16 (scripted bridge:
  close idempotence, closed-owner rejection, status/message mapping, spec parsing, predict copy,
  submit/wait/result/release, timeout/cancel/poll, queue dispatch) and `EdgeFlowCAbiTests` 4/4 (real
  C ABI: version/status strings, invalid config → `INVALID_ARGUMENT` + message, engine lifecycle,
  unknown model → `NOT_FOUND`, success clears the last error, closed engine local rejection)
- `swiftc -target arm64-apple-ios16.0-simulator` typecheck + link against the simulator slice → OK
- `bash bindings/ios/run-simulator-probe.sh` → `Probe.app` on iPhone 18 Pro simulator (iOS 27.3):
  10 checks PASS (library linked, abi/version, invalid config `INVALID_ARGUMENT` + message, engine
  create, unknown model `NOT_FOUND`, idempotent close, closed engine local rejection) —
  `SIMULATOR PROBE OK`
- Physical iOS device: **unverified**; ExecuTorch on iOS: **unverified**

**Next:** W7-A04 — React Native and Expo Facade
