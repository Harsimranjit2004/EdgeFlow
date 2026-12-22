# What EdgeFlow Lens needs from future EdgeFlow SDK releases

`@harsimranjit/edgeflow-sdk@2.2.0` already ships what Phase 1 needed: an iOS native module, the
prebuilt EdgeFlow runtime + ExecuTorch archives, an Expo config plugin, and a reference camera
view that runs the bundled Face Mesh model on-device (`EdgeFlowCameraView` + `liveMetrics()`).
The M0 facade (`createEngine / createPredictor / warm / predict`) runs for real on device, which
is what the Photo Coach and Face Effects Studio use.

This document lists the gaps that remain for the rest of the product (see `docs/phase0/` for the
full model/licensing/UX research and `15-sdk-boundary-correction.md` for the boundary rule).

## 1. Generic live camera and predictor branches (biggest unlock)

Today the only live path is the package's Face Mesh reference view. It is front-camera only,
hardcodes `facemesh.pte`, draws its own mesh/filter overlays, draws its own HUD label, and exposes
only aggregate metrics to JS — no landmarks, no snapshot, no second model.

Needed public API (names are proposals; document them in the package first):

```ts
const live = await sdk.createLiveCamera({
  camera: "front" | "back",          // switch at runtime
  queue: "latest-only",              // capacity 1, one inference in flight
  models: [{ name: "facemesh", version: "1.0.0", outputs: "landmarks" }],
});
live.onResult((r) => {
  // r.sequence, r.captureTimestampMs, r.ageMs, r.landmarks (Float32Array 468×3), r.presence
});
live.onMetrics((m) => { /* same counters as today, per model branch */ });
live.onError((e) => { /* permission / camera / model / interruption */ });
await live.start(); await live.pause(); await live.resume(); await live.stop(); await live.dispose();
```

Contract requirements:

- No raw frames over the JS bridge; landmarks/results are small typed arrays or an opaque result
  handle readable on demand.
- App owns rendering (move `filterStyle` overlays and the HUD out of the SDK per the boundary
  correction); SDK owns capture, queueing, timestamps, stale discard, model lifecycle.
- Snapshot/capture API (`live.capturePhoto()`) so the Camera tab can have a real shutter.
- Bounded queue with per-reason drop counters; pause stops inference; unmount/stop releases
  frames, predictor and engine exactly once.
- A multi-model variant (face + segmentation, detector + classifier) that internally uses M5
  admission / M6 DAG when those are wired, reported honestly as EdgeFlow scheduling.

## 2. Model lifecycle, trust and runtime bindings in the language facade

- M1 install/select/verify/list/remove, M2 signed metadata verification (Ed25519, trust roots,
  rotation, freshness/replay floors), M3 pinned resolver + capability snapshot (`PROBE_NEEDED`,
  never a silent fallback).
- M8 predictor registry + typed contracts so the app can request "person segmentation at
  520×520" instead of hardcoding tensor layouts in app code.
- Until these ship, the Models tab keeps app-level size + SHA-256 verification and must continue
  to say it is not EdgeFlow registry-signed trust.

## 3. More on-device models as verified packs

- LRASPP MobileNetV3 (or MediaPipe Image Segmenter) for live background blur/replace.
- SSDLite320 MobileNetV3 / EfficientDet-Lite0 for broad object categories.
- MobileNetV3 Small for scene labels.
- A commercially cleared image embedding model (MobileCLIP weights are research-only).
- Depth Anything V2 Small (license review) for on-demand depth effects.
- Each pack: manifest with license/attribution/size/sha256/input-output contract/runtime
  requirements, exported to `.pte` (single input / single output — ABI v1 wraps multi-output
  heads at export time), benchmarked on device.

## 4. Telemetry / reliability bindings (M7/M9)

- Public M7 export or readable snapshot for app diagnostics (structured numeric only, off by
  default in core).
- Public M9 policies if the app should use SDK retries/breakers/fallback ladders instead of
  its own error copy.

## 5. Android

- Kotlin/JNI native module + CameraX adapter + prebuilt Android runtime archives, an Expo config
  plugin branch for Android, and physical-device evidence (G13/G15 remain open in the SDK repo).
  Until then EdgeFlow Lens is iOS-only.

## 6. Package hygiene

- Keep the package README/version notes current with the registry (2.2.0 README still describes
  the 2.1.0 surface in places).
- Let apps override `NSCameraUsageDescription` cleanly (the plugin overwrites app-provided copy;
  Lens works around it with an earlier-ordered config plugin).
- Keep the reference camera view's HUD off by default or a prop — it is technical text in a
  consumer camera UI.
