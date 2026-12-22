# @harsimranjit/edgeflow-sdk — EdgeFlow SDK v2.1 iOS native reference module + RN/Expo facade

> **Status: host + iOS reference pilot; NOT a universal mobile release.**
> Version `2.2.0` adds **native AR filter overlays (glasses, hat, paint, neon)** to the iOS native module and bundled FaceMesh reference camera view. M1–M10 language bindings remain **gated**; Android native support is not
> included in this release. Bundled FaceMesh is a licensed reference artifact and is **not**
> M1/M2 registry/trust-verified.

## Package contents

| Path | Role |
|---|---|
| `dist/src/{index,native,types}.{js,d.ts}` | M0 async facade, legacy bridge codec adapter, status/run types, `LiveMetrics`, `BUNDLED_FACEMESH_MODEL`, `LIVE_REFERENCE_CAMERA_COMPONENT` |
| `native/ios/EdgeFlowModule.mm` | Native `EdgeFlow` module: engine/predictor/run calls over frozen C ABI v1, plus `getLiveStats` |
| `native/ios/EdgeFlowCameraView.mm` + `EdgeFlowLiveStats.h` | Bundled **FaceMesh reference camera view** (AVFoundation front camera → Apple Vision face crop → EdgeFlow predictor on ExecuTorch → native mesh overlay, bounded latest-frame queue, sequence/timestamps, stale discard, metrics) |
| `native/ios/include/` | Public EdgeFlow C ABI headers + builtin resolver declaration |
| `native/ios/runtime/{iphoneos,iphonesimulator}/` | Prebuilt EdgeFlow runtime + ExecuTorch 1.5.0 static archives |
| `native/ios/assets/facemesh.pte` + license | Bundled FaceMesh reference model (Apache-2.0; sha256 `01a62af2…ee8a`; 2,470,068 bytes); see `assets/README.md` |
| `app.plugin.js` + `plugins/withEdgeFlowNative.js` | Expo config plugin: copies native sources/model, adds camera permission string, header search path and runtime linker flags |

## Install and Expo setup

```bash
npm install --save-exact @harsimranjit/edgeflow-sdk@2.2.0
```

Add the config plugin to `app.json` (or `app.config.js`):

```json
{
  "expo": {
    "plugins": ["@harsimranjit/edgeflow-sdk"]
  }
}
```

Then prebuild and build a custom development build (Expo Go cannot load custom native modules):

```bash
npx expo prebuild --platform ios
cd ios && pod install
# build/install with your iOS development team, e.g. xcodebuild ...
```

The plugin currently supports **iOS only**. Android is not packaged in 2.2.0.

## Public usage

### M0 facade (native now resolves on iOS dev builds)

```ts
import { createEdgeFlow, BUNDLED_FACEMESH_MODEL, LIVE_REFERENCE_CAMERA_COMPONENT, statusNameFor } from "@harsimranjit/edgeflow-sdk";

const edgeflow = createEdgeFlow();
if (edgeflow.available) {
  console.log(edgeflow.sdkInfo);            // sdkVersion 2.2.0, abiVersion 1
  console.log(edgeflow.capabilityReport()); // 11 domains; M1–M10 binding gated
  const engine = await edgeflow.createEngine({ maxSessions: 1, storageRoot: "models" });
  const predictor = await engine.createPredictor("facemesh.pte"); // bundled model staged on createEngine
  await predictor.warm();
  // predictor.predict(Float32Array) / predictor.predictViaRun(...) work over the legacy base64 codec adapter
  await predictor.close();
  await engine.close();
}
```

The default native lookup wraps the packaged legacy bridge module, converting `Float32Array` ↔ base64
for `predict`, `submit` and `runResult`; handles remain opaque numeric tokens and no pointers cross JS.

### Bundled FaceMesh reference camera view

The package's Expo plugin registers a native view manager named **`EdgeFlowCameraView`**
(`LIVE_REFERENCE_CAMERA_COMPONENT`). It owns the front camera, Apple Vision face crop, 192×192 RGB f32
preprocessing, `ef_predictor_predict`, 468-landmark mesh overlay, bounded capacity-1 latest-frame queue,
one in-flight inference, sequence + capture timestamp binding, stale-result discard (>150 ms), no-face
overlay clearing, and measured metrics. Frames and landmarks never cross the JS bridge.

```tsx
import { requireNativeComponent } from "react-native";

const EdgeFlowCameraView = requireNativeComponent("EdgeFlowCameraView");

<EdgeFlowCameraView
  style={{ flex: 1 }}
  paused={false}          // pause inference (preview stays live)
  meshVisible={true}      // hide/show overlay without stopping camera
  overlayStyle="combined" // "outline" | "points" | "combined"
  filterStyle="glasses"   // "none" | "glasses" | "hat" | "paint" | "neon"
/>
```

Mount the view only when the user taps Start (camera permission is requested by iOS at that point).
Unmounting stops the session and releases pending frames, engine and predictor. The bundled model
`facemesh.pte` is staged from the app bundle into `Documents/models` by the native module — it is a
reference artifact and does **not** pass M1/M2 signed trust checks; callers must not describe it as
registry-verified.

### Live metrics

```ts
import type { LiveMetrics } from "@harsimranjit/edgeflow-sdk";

const metrics: LiveMetrics = await edgeflow.liveMetrics();
// queueCapacity, cameraFrames, processedFrames, queueDrops, queueHighWater, queueDepth,
// staleResults, staleThresholdMs, predictErrors, lastResultSeq, lastCaptureTimestampMs,
// lastAgeMs, footprintMB, cameraFps, inferFps, renderFps, inferMs, e2eMs,
// inferP50/P95/P99Ms, e2eP50/P95/P99Ms, renderFrames, faceDetected, presence,
// streamState ("idle" | "starting" | "camera_active" | "paused" | "permission_denied" |
//              "camera_unavailable" | "model_unavailable" | "stopped"), lastError, samples
```

Percentiles are computed from a native 128-sample ring buffer (p50/p95/p99). Drop reasons currently
reported are queue-overwrite drops (`queueDrops`); AVFoundation late-frame discards are controlled by
`alwaysDiscardsLateVideoFrames` and are not separately countable through the public API.

## Model identity (bundled reference)

```ts
import { BUNDLED_FACEMESH_MODEL } from "@harsimranjit/edgeflow-sdk";
// name "facemesh", version "1.0.0", license "Apache-2.0 (FACEMESH_LICENSE.txt)",
// sizeBytes 2470068, sha256 01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a,
// input "[1,3,192,192] float32 RGB [0,1], channels-first; Apple Vision face-box square crop",
// output "[1,1405] float32 = 468 landmarks x 3 coordinates + 1 presence score",
// trustStatus "bundled reference artifact; not M1/M2 registry-verified"
```

## What remains gated / out of scope in 2.2.0

- M1 model install/select/verify, M2 signed trust, M3 runtime resolver, M4–M9 language bindings and
  generic M10 public stream API are **not exported** (`CAPABILITY_REPORT` gated).
- The camera view is a **FaceMesh reference workload** packaged for first-party demo; generic
  model/camera adapter APIs remain future work.
- Android native module, device evidence, zero-copy claims, compressed archives, Flutter/Unity/Python
  SDK targets: out of scope/unverified.
- iOS runtime archives are built for arm64 iphoneos and iphonesimulator; app target deployment target
  is set to iOS 17.0 by the plugin.

## Verification (host)

```bash
npm test        # tsc build + node --test dist/test/*.test.js -> 19/19 host tests
npm run typecheck
npm pack        # verify native files/plugin/model are in the tarball
```

## License

MIT — see `LICENSE`. Bundled FaceMesh model/architecture is Apache-2.0; see
`native/ios/assets/FACEMESH_LICENSE.txt`. Copyright (c) 2026 Harsimranjit Singh.
