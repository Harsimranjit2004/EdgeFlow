# ADR-0013 — iOS native integration (W7-A03)

**Status:** accepted · **Date:** 2026-12-20 · **Scope:** M0 / W7 — Mobile Device Integration
**Assignment:** W7-A03 — iOS Native Integration · **Contract:** ADR-0011

## Context

W7-A01 froze the boundary (21 approved `ef_*` functions, closeable handles, copied outputs, worker-only
blocking calls, typed errors). This ADR records the iOS toolchain pins and the Swift package in
`bindings/ios/`. No public C header, export or status code changes.

## Decisions

| # | Decision | Value |
|---|---|---|
| D1 | Distribution | Swift Package `EdgeFlow` (`bindings/ios/Package.swift`, tools 5.9) with a binary target `CEdgeFlow` pointing at the generated `Artifacts/CEdgeFlow.xcframework` (gitignored) and a Swift facade target `EdgeFlow` |
| D2 | Deployment targets | iOS **16.0**; macOS **13.0** (host `swift test` slice) |
| D3 | Toolchain | Xcode **27.3**, Swift 6.4.4 (package compiled in Swift 5 language mode), iOS SDK 27.3, CMake 4.3.2 host + CMake iOS platform modules |
| D4 | Framework slices | Static `CEdgeFlow.framework` per slice: `ios-arm64`, `ios-arm64-simulator`, `macos-arm64`; built by `bindings/ios/build-frameworks.sh` with `EDGEFLOW_STANDALONE_CORE=ON` and the new core option `EDGEFLOW_CORE_LIBRARY_TYPE=STATIC` (default stays `SHARED` for host lanes) |
| D5 | Framework layout | `Headers/edgeflow/*.h` (copied public headers), generated `Headers/edgeflow_umbrella.h`, `Modules/module.modulemap` (`framework module CEdgeFlow`, umbrella header) — the modulemap must live under `Modules/`, not `Headers/`, for SwiftPM/clang to discover the module |
| D6 | C surface | `CAbiBridge` calls only the 21 approved functions: configs built on the stack with `storage_root` inside `withCString`, specs via `ef_predictor_input_spec`, input passed as a call-scoped buffer pointer, outputs copied out of `ef_buf_data` before `ef_buf_release`, size mismatch → `EF_RUNTIME_ERROR` without touching memory outside the array |
| D7 | Swift facade | `EdgeFlow` enum (abiVersion/version/loadError/isAvailable/engine), `EdgeFlowResult<T>` (`.success`/`.failure(EdgeFlowError)`), `EdgeFlowEngine`/`EdgeFlowPredictor`/`EdgeFlowRun` with `close()` guarded by `NSLock`; close is idempotent and calls native destroy/release once; closed owners reject locally with `INVALID_HANDLE` (`"<owner> is closed"`); `deinit` calls `close()` only as a leak backstop — explicit `close()` is the contract |
| D8 | Threading | Blocking methods (`createPredictor`, `warm`, `predict`, `predictViaRun`, `wait`) are synchronous on the caller's thread and documented worker-only; async helpers take caller-supplied `workQueue` and `completionQueue` `DispatchQueue`s — no hidden scheduler, no main-queue posting inside the facade |
| D9 | Error mapping | status → `EdgeFlowError(status, ef_status_string, ef_last_error_message)` read immediately on the same thread; `EF_*` constants cast to `Int32`; `ef_run_state_t` handled as the C enum type |
| D10 | Load failure | Static linkage resolves symbols at link/launch; `loadError()` stays in the bridge contract and returns `nil` once linked (dynamic packaging would surface a dlopen failure there). `EdgeFlow.engine`/`createPredictor` still check it first → `NOT_SUPPORTED` |
| D11 | Platform matrix | iOS simulator slice compiles, links and **runs** (`Probe.app` on iPhone 18 Pro simulator, iOS 27.3, `SIMULATOR PROBE OK`); physical device **unverified**; ExecuTorch on iOS **unverified** (standalone core) |

## Files

| Path | Role |
|---|---|
| `bindings/ios/Package.swift` | Swift package (binary target `CEdgeFlow` + `EdgeFlow` target, `-lc++`) |
| `bindings/ios/build-frameworks.sh` | builds 3 core slices, assembles frameworks, `xcodebuild -create-xcframework` |
| `bindings/ios/Sources/EdgeFlow/EdgeFlow.swift` | Swift facade + `CAbiBridge` |
| `bindings/ios/run-simulator-probe.sh`, `bindings/ios/Samples/SimulatorProbe/Probe.swift` | builds `Probe.app` for the simulator slice, installs and runs it on an iOS simulator; requires `SIMULATOR PROBE OK` |
| `bindings/ios/Tests/EdgeFlowTests/EdgeFlowFacadeTests.swift` | 16 fake-bridge tests (close, local rejection, status/message mapping, spec, predict copy, submit/wait/result/release, timeout/cancel/poll, queue dispatch) |
| `bindings/ios/Tests/EdgeFlowTests/EdgeFlowCAbiTests.swift` | 4 tests against the real C ABI (host macOS slice) |

## Evidence

| Check | Result |
|---|---|
| `build-frameworks.sh` | xcframework with `ios-arm64`, `ios-arm64-simulator`, `macos-arm64`; each slice `lipo` arm64 and 21 `ef_*` global symbols (`nm`) |
| `swift test` (macOS arm64 host) | **20 / 20** (4 C ABI + 16 facade), 0 failures |
| iOS simulator compile + link | `swiftc -typecheck` / `-emit-executable` for `arm64-apple-ios16.0-simulator` against the simulator slice OK; binary references `ef_abi_version`/`ef_engine_create` |
| iOS simulator runtime | `bindings/ios/run-simulator-probe.sh` → `Probe.app` on iPhone 18 Pro simulator (iOS 27.3): 10 checks PASS, `SIMULATOR PROBE OK` |
| Physical iOS device | **unverified** (none attached) |
| ExecuTorch on iOS | **unverified** (standalone core only) |

## Unresolved

App/example integration project, dynamic framework packaging, iOS device instrumentation, simulator
runtime smoke, XCFramework binary distribution (artifact is generated, not committed).
