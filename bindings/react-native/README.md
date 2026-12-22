# @edgeflow/react-native — W7-A04 facade

Typed, async-only React Native / Expo facade over the approved EdgeFlow C ABI
(`docs/decisions/ADR-0011-mobile-boundary-contract.md`,
`ADR-0014-react-native-facade.md`). It is transport and typing only — all policy
(compatibility, admission, resources) stays in the EdgeFlow core.

## What is here

| Path | Role |
|---|---|
| `src/types.ts` | status codes, `EdgeFlowError`, `TensorSpec`, `RunState`, `NativeEdgeFlowModule` (async-only native contract) |
| `src/native.ts` | default TurboModule / NativeModule lookup (`EdgeFlow`), returns `null` outside RN or in Expo Go |
| `src/index.ts` | public facade: `createEdgeFlow(module?)`, `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun` |
| `test/edgeflow.test.ts` | 16 host tests over a scripted native module (shared contract cases C01–C16) |

## Pins

| Item | Value |
|---|---|
| Node (host tests) | 25.8.2 (uses built-in `node --test`) |
| TypeScript | 6.0.3 (`NodeNext`, strict) |
| `@types/node` | 26.6.12 |
| Peer | `react-native >= 0.76` (optional; injected in tests) |
| New Architecture | **proposed** — the `NativeEdgeFlowModule` contract is TurboModule-spec-shaped; whether the app uses TurboModule or legacy `NativeModules` bridge is selected when the native module target (Kotlin/Swift) is generated in a development build |
| Expo strategy | **development build / prebuild** — Expo Go cannot load arbitrary custom native modules; `createEdgeFlow()` outside a dev build reports an actionable `NOT_SUPPORTED` loadError |

## Usage

```ts
import { createEdgeFlow } from "@edgeflow/react-native";

const edgeflow = createEdgeFlow();          // resolves TurboModule/NativeModule "EdgeFlow"
if (!edgeflow.available) {
  console.warn(edgeflow.loadError);         // e.g. running in Expo Go
} else {
  const engine = await edgeflow.createEngine({ maxSessions: 4, storageRoot: "models" });
  try {
    const predictor = await engine.createPredictor("tinycnn");
    const output = await predictor.predict(inputFloat32Array); // copied Float32Array
    await predictor.close();
    void output;
  } finally {
    await engine.close();                      // idempotent, releases once
  }
}
```

## Testing (host)

```bash
cd bindings/react-native
npm install
npm test            # tsc build + node --test dist/test/*.test.js -> 16/16
```

## Not verified here

No React Native / Expo development build was produced or run on an emulator or
device in this environment; the native module implementation (turbomodule
codegen or legacy bridge over the Kotlin/Swift facades) and example app are
proposed for a follow-up build. See `docs/mobile/support-matrix.md` and
`docs/mobile/w7-w8-handoff.md`.

## M14 SDK v2
Version 2.0.0 adds status codes 12–19, `SDK_VERSION`, `CAPABILITY_REPORT`, `sdkInfo`/`capabilityReport()`; host tests 19/19. M1–M10 language surfaces are gated rows. Expo dev build/device remain Unverified.
