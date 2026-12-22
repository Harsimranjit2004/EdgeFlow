# M11 Step 2 — Live camera frames, bounded latest-frame queue, basic overlay (physical iPhone 18 Pro)

- Date: 2026-12-22 (UTC run)
- Device: iPhone 18 Pro (iPhone19,2), UDID `00008160-001C7D2C2EA0000A`, iOS 27.0.1
- App: `com.harsimranjit.edgeflowfacemesh` (signed Debug build, Metro dev JS, no per-frame JS bridge)
- Screenshot: `docs/evidence/m11/ios-device-step2-live-queue.png`
- Pipeline: AVCaptureSession front camera 640×480 @ ~30 fps BGRA → Apple Vision face box → square crop 192×192 RGB f32 → EdgeFlow `ef_predictor_predict` on ExecuTorch 1.5.0 (`facemesh.pte`) → 468 landmarks → native CAShapeLayer mesh overlay.

## Implemented for step 2

- **Explicit bounded latest-frame queue, capacity 1** in `EdgeFlowCameraView.mm`: capture callback only retains the newest `CMSampleBuffer`; if a pending frame already exists it is released and counted in `queueDrops`, so the camera callback never waits for inference. A single native worker drains only the latest pending frame.
- **Metrics** shared via `EdgeFlowLiveStats.h`: `cameraFrames`, `processedFrames`, `queueDrops`, `predictErrors`, `cameraFps`, `inferFps`, `inferMs`, `e2eMs`, `inferP50/P95`, `e2eP50/P95`. Inference timing wraps `ef_predictor_predict`; end-to-end timing is capture arrival → prediction completion.
- **HUD + Step 2 card** show camera/inference fps, latency percentiles, drops, processed/camera counts and prediction errors. JS polls `getLiveStats` once per second for logging only; frames never cross the JS bridge.
- **Basic mesh overlay** (face oval, eyes, brows, lips, nose contours + 468 points) already present and validated live.
- **No zero-copy claim**: the prototype copies BGRA → upright CIImage → crop CGImage → RGBA8 → float32 tensor.

## Device measurements (console log sample, 21+ seconds of live run)

Start snapshot:
```json
{"inferFps":21.20222677625395,"processedFrames":100,"cameraFrames":118,"samples":100,"predictErrors":0,"e2eMs":81.79458333324874,"e2eP95Ms":83.18970833352068,"queueCapacity":1,"queueDrops":17,"inferMs":40.9965,"inferP50Ms":40.309125,"inferP95Ms":41.379333,"e2eP50Ms":64.50258332915837,"cameraFps":24.87766935149078}
```
Latest snapshot:
```json
{"inferFps":21.162277327040925,"processedFrames":504,"cameraFrames":591,"samples":128,"predictErrors":0,"e2eMs":65.94370833045105,"e2eP95Ms":84.60370833199704,"queueCapacity":1,"queueDrops":86,"inferMs":40.606708,"inferP50Ms":40.906042,"inferP95Ms":41.36075,"e2eP50Ms":65.60016667208401,"cameraFps":24.900814612019616}
```
Summary at latest snapshot: camera ~24.9 fps, inference ~21.2 fps, inference p50 41 ms / p95 41 ms, end-to-end p50 66 ms / p95 85 ms, queue drops 86 out of 591 camera frames (504 processed), prediction errors 0, queue capacity 1. The mesh overlay remained at presence 1.000 with Vision face detection active on the device screen.

## Scope boundaries

- Host fixture/language-facade M10 stream APIs are still not wired into this iOS prototype; the explicit latest-frame queue lives in the iOS example source adapter, pending promotion into the shared stream data plane.
- No multi-model scheduling, no adaptive policy, no zero-copy claim, no Android evidence yet (step 4).
- VisionCamera v5 is not used yet; this step is the native AVFoundation source adapter baseline before testing VisionCamera in step 3.
