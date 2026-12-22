# @harsimranjit2004/edgeflow-sdk — EdgeFlow SDK v2 host-verified pilot

> **Status: host-verified pilot; NOT a universal mobile release and not yet published.**
> Package identity (`@harsimranjit2004/edgeflow-sdk`) is owner-approved for the pilot;
> npm scope ownership and registry authentication are still unconfirmed. License: **MIT**
> (repository `LICENSE`). Do not publish until the W15 release gate reports publish-ready.
>
> **Device checks still missing (Unverified):** physical Android device, physical iOS
> device, Expo custom development build / React Native native module target, M14
> simulator/emulator runs, R8/minification device validation, real ExecuTorch mobile
> runtime, manual browser/screen-reader review. M1–M10 language facade methods are
> **gated**; only the curated M0 workflow is exposed. Zero-copy, camera/native-buffer
> claims, M11–M13, and Flutter/Unity/Python SDK targets are out of scope.

Typed, async-only React Native / Expo facade over EdgeFlow's frozen C ABI v1 (151
additive exports; SDK surface `2.0.0` is separate from C ABI v1). Transport and typing
only — model/trust/runtime/session/scheduler/pipeline/reliability policy stays in the
EdgeFlow core.

## Package contents

| Path | Role |
|---|---|
| `dist/src/types.js` / `.d.ts` | Status codes 0–19, `EdgeFlowError`, `TensorSpec`, `RunState`, `SdkInfo`, `SdkCapability`, async native module contract |
| `dist/src/native.js` | Default TurboModule/NativeModule lookup; returns null outside RN / in Expo Go |
| `dist/src/index.js` | `createEdgeFlow`, `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun`, `SDK_VERSION`, `CAPABILITY_REPORT` |
| `README.md` | This document |

## Install (after publication is approved and completed)

```bash
npm install @harsimranjit2004/edgeflow-sdk@2.0.0
```

Expo Go cannot load arbitrary custom native modules. Use an Expo **custom development
build / prebuild** with the EdgeFlow native module; the native module target and device
build remain **Unverified** in this repository. The package is public-access when
published; do not publish under an unowned scope.

## Usage (verified M0 workflow)

```ts
import { createEdgeFlow, EdgeFlowError } from "@harsimranjit2004/edgeflow-sdk";

const edgeflow = createEdgeFlow();
if (!edgeflow.available) {
  console.warn(edgeflow.loadError); // Expo Go / missing native module
} else {
  console.log(edgeflow.sdkInfo);        // sdkVersion 2.0.0, abiVersion 1
  console.log(edgeflow.capabilityReport()); // 11 domains; M1–M10 binding gated

  const engine = await edgeflow.createEngine({ maxSessions: 4, storageRoot: "models" });
  try {
    const predictor = await engine.createPredictor("tinycnn");
    try {
      await predictor.warm();
      const output = await predictor.predict(new Float32Array([1, 2])); // copied
      void output;
    } finally {
      await predictor.close(); // exactly once; repeated close is a no-op
    }
  } finally {
    await engine.close();
  }
}
```

Handles are private numeric tokens; long work is async via Promises; outputs are copied
`Float32Array` values; closed wrappers reject locally with `invalid_handle`; errors map to
typed `EdgeFlowError` with status codes 0–19 (`conflict`, `pinned`, `integrity`, `stale`,
`quota`, `untrusted`, `archive_rejected`, `busy` included). No raw pointers cross into JS.
The standalone mobile core registers no ExecuTorch runtime, so `createPredictor` returns
`NOT_FOUND` until a runtime is linked.

## Verification (host)

```bash
npm ci
npm test        # tsc build + node --test dist/test/*.test.js -> 19/19 host tests
```

Release metadata, channels, checksums, rollback and missing device evidence are documented
in `docs/releases/` and `bindings/release/`. See the developer website
(https://harsimranjit2004.github.io/EdgeFlow/ once Pages deployment is enabled) for setup,
theory, binding guides and the compatibility matrix.

## License

MIT — see the repository `LICENSE`. Copyright (c) 2026 Harsimranjit Singh.
Public npm publication remains blocked until npm authentication/scope ownership and
published-artifact checks pass.
