# W7 A04 — React Native and Expo Facade

**State:** `done` (RN/Expo development build unverified)

Typed, async-only TypeScript facade over the approved EdgeFlow C ABI with a
TurboModule-spec-shaped native module contract. Contract: ADR-0011; decisions: ADR-0014.

## Pins selected (ADR-0014 D1–D4, D11)

| Item | Value |
|---|---|
| Package | `@edgeflow/react-native` (`bindings/react-native/`, private, `package-lock.json` committed) |
| Node (host tests) | 25.8.2 (`node --test`) |
| TypeScript | 6.0.3 (`NodeNext`, strict, `esModuleInterop`), `@types/node` 26.6.12 |
| Peer | `react-native >= 0.76` (optional; injected in tests) |
| Native module contract | `NativeEdgeFlowModule` — async-only, Promise-returning, plain JS values (TurboModule-spec-shaped) |
| New Architecture / mechanism | **proposed**: TurboModule vs legacy `NativeModules` bridge selected when the native module target is generated in a dev build |
| Expo strategy | Development build / prebuild only; Expo Go cannot load arbitrary native modules and is not claimed |

## Implementation

1. `src/types.ts` — status codes (0–11, no new codes), `EdgeFlowError`, `TensorSpec`, `RunState`,
   `NativeEdgeFlowModule` (18 async methods mirroring the approved C ABI calls), `statusNameFor`.
2. `src/native.ts` — default lookup (`TurboModuleRegistry.get("EdgeFlow")` → `NativeModules.EdgeFlow`),
   returns `null` outside RN; never throws.
3. `src/index.ts` — `createEdgeFlow(module?)`; `EdgeFlowEngine`/`EdgeFlowPredictor`/`EdgeFlowRun`
   with private numeric handle tokens, idempotent `async close()` releasing once, local
   `invalid_handle` rejection after close, `Float32Array` output copies, `RUNTIME_ERROR` on result
   length mismatch, `predictViaRun` = submit → wait → result → release in `finally`, no scheduler.
4. `test/edgeflow.test.ts` — 16 host tests over a scripted `FakeNativeModule` (contract cases
   C01–C16, same contract as the Kotlin and Swift suites).

## Acceptance criteria

- [x] Facade exposes only approved-edgeflow operations; no invented C function names
- [x] Handles private to wrappers; release exactly once; closed owners reject locally
- [x] Errors map to typed `EdgeFlowError(status, statusName, message)`; missing module → `NOT_SUPPORTED`
- [x] No synchronous blocking on the JS thread (Promise-only native contract; verified by test)
- [x] Output data returned as copies (`Float32Array` copies); no native pointers in JS
- [x] Version pins and lockfile recorded; README documents Expo Go limitation
- [ ] Minimal Expo/RN development build on Android and iOS — **unverified** (no RN toolchain run)
- [ ] Native module implementation (TurboModule/JSI target) — **proposed**

## Evidence

- `npm test` → **16 / 16** passed (tsc strict build + `node --test dist/test/*.test.js`)
- Coverage: loadError/missing module, engine close idempotence/release once, closed-engine local
  rejection, status/message mapping, spec parsing, predict copy, predictor closed local rejection,
  warm mapping, submit/wait/result/release once, poll/cancel, wait timeout rejection, predictViaRun
  pipeline, non-blocking JS thread check
- RN/Expo development build, emulator and device runs: **unverified**

**Next:** W7-A05 — Mobile Conformance and Device Validation
