# ADR-0014 — React Native / Expo facade (W7-A04)

**Status:** accepted · **Date:** 2026-12-20 · **Scope:** M0 / W7 — Mobile Device Integration
**Assignment:** W7-A04 — React Native and Expo Facade · **Contract:** ADR-0011

## Context

W7-A01 froze the boundary; A02 and A03 provided Kotlin/JNI and Swift native facades. This ADR records
the TypeScript facade in `bindings/react-native/`. No public C header, export or status code changes;
no policy or scheduler is added.

## Decisions

| # | Decision | Value |
|---|---|---|
| D1 | Module mechanism | Async-only `NativeEdgeFlowModule` interface (TurboModule-spec-shaped, plain JS values, Promise-returning). The concrete RN binding (TurboModule codegen vs legacy `NativeModules` bridge) is **proposed** and selected when the native module target is generated in a development build |
| D2 | Lookup | `loadDefaultNativeModule()` resolves `TurboModuleRegistry.get("EdgeFlow")` then `NativeModules.EdgeFlow`; returns `null` outside RN or when absent |
| D3 | Missing module | `createEdgeFlow()` without a module reports `loadError` and rejects calls with `NOT_SUPPORTED` before any native call; the message names the development-build requirement and the Expo Go limitation |
| D4 | Expo strategy | Custom dev build / prebuild only. Expo Go cannot load arbitrary custom native modules and is never claimed as a supported environment |
| D5 | Dependency injection | `createEdgeFlow(module?)` accepts an explicit module; tests inject a scripted `FakeNativeModule` — no `react-native` import is required to test the facade |
| D6 | Ownership | Handles are numeric tokens kept private in `EdgeFlowEngine` / `EdgeFlowPredictor` / `EdgeFlowRun`; close is idempotent (`async close()`), releases the native handle once, and sets the handle to `null` before awaiting so concurrent calls reject locally |
| D7 | Post-close behaviour | After close, methods reject with `EdgeFlowError(2, "invalid_handle", "<owner> is closed")` without touching the native module |
| D8 | Output copy | `predict` / `runResult` wrap native `Float32Array` results in a new `Float32Array` copy; `run.result()` additionally checks the length against the output spec and rejects with `RUNTIME_ERROR` on mismatch; no native buffer or view escapes |
| D9 | Threading | Every native operation returns a Promise; blocking work is executed by the platform module on a native worker, never on the JS thread. The facade has no scheduler and adds no dispatch (`predictViaRun` = submit → wait → result → release, all awaited, run released in `finally`) |
| D10 | Error mapping | Native rejections are mapped from `{ code, statusName?, message? }` to `EdgeFlowError(status, statusName, message)` with `statusNameFor(code)` fallback; local rejections use canonical names (`closedError`, `unavailableError`) |
| D11 | Toolchain pins | Node 25.8.2 (host `node --test`), TypeScript 6.0.3 (`NodeNext`, strict, `esModuleInterop`), `@types/node` 26.6.12; `package-lock.json` committed; `node_modules/` and `dist/` gitignored |
| D12 | Evidence limit | Host tests (16/16) prove wrapper lifecycle, error mapping and async behaviour. No RN/Expo development build, emulator or device run was produced — marked **unverified** |

## Files

| Path | Role |
|---|---|
| `bindings/react-native/src/types.ts` | status codes, `EdgeFlowError`, `TensorSpec`, `RunState`, native module contract |
| `bindings/react-native/src/native.ts` | default native module lookup with graceful `null` |
| `bindings/react-native/src/index.ts` | `createEdgeFlow`, engine/predictor/run wrappers |
| `bindings/react-native/test/edgeflow.test.ts` | 16 host tests (contract cases C01–C16) |
| `bindings/react-native/README.md` | pins, usage, limitations |
| `bindings/react-native/package.json`, `tsconfig.json`, `package-lock.json` | pins and build config |

## Evidence

| Check | Result |
|---|---|
| `npm test` (`tsc` build + `node --test`) | **16 / 16** passed, 0 failures |
| TypeScript build | strict `NodeNext` compile clean, declarations emitted |
| RN / Expo development build (Android + iOS) | **unverified** — not produced in this environment |
| Emulator / device facade run | **unverified** |
| Native module implementation (TurboModule/JSI target) | **proposed** |

## Unresolved

Concrete TurboModule spec/codegen target, example Expo development build, JS-thread responsiveness
measurement on device, bridge reload / unmount teardown tests on a real RN runtime.
