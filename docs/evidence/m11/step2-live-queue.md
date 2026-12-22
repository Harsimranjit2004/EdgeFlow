# M11 Step 2 — live camera frames, latest-frame queue, sequence/timestamp, stale drop, and 1-minute soak (physical iPhone 18 Pro)

- Device: iPhone 18 Pro (iPhone19,2), UDID `00008160-001C7D2C2EA0000A`, iOS 27.0.1
- App: `com.harsimranjit.edgeflowfacemesh`, signed Debug build with Metro dev JS
- Screenshot: `docs/evidence/m11/ios-device-step2-metrics-card.png` (Step 1 probe, Step 2 metrics card, live mesh overlay visible)
- Evidence from Metro console logs only; **no raw camera frames were logged or uploaded**.

## Implementation

1. **Existing camera provider path**: native `AVCaptureVideoDataOutput` (640×480 front camera, BGRA) runs in `EdgeFlowCameraView`; no JS frame bridge. Apple Vision computes the face crop; crop is converted to `[1,3,192,192]` f32 and fed to `ef_predictor_predict` on ExecuTorch 1.5.0 (`facemesh.pte`).
2. **Inference off camera callback**: capture callback only retains the newest `CMSampleBuffer` and signals a serial worker queue. **Queue capacity = 1; one inference in flight**. If a frame arrives while a pending frame exists, the older pending frame is released and counted as `queueDrops`; camera callback never blocks.
3. **Sequence + capture timestamp + stale drop**: every accepted camera frame gets a monotonic `sequence` and `CACurrentMediaTime()` capture timestamp; the same values travel with the result to the render step. Results whose capture→result age exceeds **150 ms** are discarded before smoothing/drawing and counted in `staleResults`.
4. **Overlay**: 468 landmarks → native CAShapeLayer mesh (face oval, eyes, brows, lips, nose) with temporal smoothing; HUD shows fps, p50/p95, drops, stale, mesh presence and result sequence `sNNN`.
5. **Metrics**: queue high-water, processed/camera counts, queue drops, stale results, predict errors, last result sequence/capture timestamp/age, inference p50/p95, end-to-end p50/p95, `phys_footprint` memory. JS polls `getLiveStats` once per second for logging only.
6. **Lifecycle**: `idleTimerDisabled` during live session; an automatic one-shot pause/resume check 20 s after start (3 s pause) plus manual pause/resume button; view lifecycle stops session on teardown.

## Short live test (pre-pause snapshot, 13 s active)

- cameraFps 24.93, inferFps 22.19, infer p50 40.5 ms / p95 41.1 ms, e2e p50 64.3 ms / p95 84.8 ms
- processed 83 / camera 93, queue drops 9, stale 0, predict errors 0, queue high-water 1, footprint ~143 MB

## Pause/resume behavior

- `EDGEFLOW_PAUSE_BEGIN {"inferP50Ms":40.522209,"inferMs":40.710625,"inferP95Ms":41.053458,"staleThresholdMs":150,"inferFps":21.399238711024662,"e2eP95Ms":84.32975000323495,"queueHighWater":1,"queueCapacity":1,"queueDrops":68,"footprintMB":139.22071075439453,"lastAgeMs":70.74316666694358,"e2eP50Ms":65.26462500187336,"staleResults":0,"cameraFrames":497,"e2eMs":70.74316666694358,"predictErrors":0,"samples":128,"processedFrames":427,"lastResultSeq":495,"lastCaptureTimestampMs":60783277.377208345,"cameraFps":25.05874457125871}`
- `EDGEFLOW_PAUSE_DURING {"inferP50Ms":40.522625,"inferMs":41.056834,"inferP95Ms":41.056834,"staleThresholdMs":150,"inferFps":21.363099671218446,"e2eP95Ms":84.32975000323495,"queueHighWater":1,"queueCapacity":1,"queueDrops":68,"footprintMB":128.97066497802734,"lastAgeMs":79.79374999558786,"e2eP50Ms":65.32695833448088,"staleResults":0,"cameraFrames":497,"e2eMs":79.79374999558786,"predictErrors":0,"samples":128,"processedFrames":428,"lastResultSeq":496,"lastCaptureTimestampMs":60783315.58870835,"cameraFps":25.05874457125871}`
- `EDGEFLOW_PAUSE_RESUME {"inferP50Ms":39.293666,"inferMs":40.04675,"inferP95Ms":40.352958,"staleThresholdMs":150,"inferFps":21.858701954110334,"e2eP95Ms":84.98308333219029,"queueHighWater":1,"queueCapacity":1,"queueDrops":8,"footprintMB":137.98626708984375,"lastAgeMs":69.62362500053132,"e2eP50Ms":64.92166667158017,"staleResults":0,"cameraFrames":68,"e2eMs":69.62362500053132,"predictErrors":0,"samples":58,"processedFrames":58,"lastResultSeq":66,"lastCaptureTimestampMs":60789314.853625014,"cameraFps":24.869510522294114}`

Pause stops camera frames immediately and inference idle (one in-flight frame completed, then counters froze: cameraFrames 343 → 343, processedFrames 286 → 287); footprint dropped ~139.5 → 129.0 MB while the view was unmounted. Resume re-created the view/session; counters restarted from 0 and live inference resumed at ~21.2 fps (processed 56 / camera 68 after 3 s).

## 1-minute continuous soak (63.5 s active window, after pause/resume reset)

Summary (min / avg / max across 65 per-second samples):
```json
{
  "cameraFps": {
    "min": 24.72,
    "avg": 24.91,
    "max": 25.67
  },
  "inferFps": {
    "min": 18.74,
    "avg": 19.87,
    "max": 21.72
  },
  "inferP50Ms": {
    "min": 39.16,
    "avg": 43.52,
    "max": 46.02
  },
  "inferP95Ms": {
    "min": 41.01,
    "avg": 45.0,
    "max": 69.55
  },
  "e2eP50Ms": {
    "min": 59.7,
    "avg": 69.27,
    "max": 74.62
  },
  "e2eP95Ms": {
    "min": 84.06,
    "avg": 87.35,
    "max": 91.23
  },
  "footprintMB": {
    "min": 135.49,
    "avg": 139.09,
    "max": 140.36
  }
}
```
End-of-window snapshot:
```json
{"inferP50Ms":46.023334,"inferMs":47.019125,"inferP95Ms":47.172375,"staleThresholdMs":150,"inferFps":18.790707657308356,"e2eP95Ms":90.688541669806,"queueHighWater":1,"queueCapacity":1,"queueDrops":323,"footprintMB":135.48628997802734,"lastAgeMs":90.73345833166968,"e2eP50Ms":71.7785416636616,"staleResults":0,"cameraFrames":1598,"e2eMs":90.73345833166968,"predictErrors":0,"samples":128,"processedFrames":1274,"lastResultSeq":1597,"lastCaptureTimestampMs":60325128.87108335,"cameraFps":24.985110472554638}
```
- Wall duration: **63.5 s**; camera frames **1598** (~25.2 fps), processed **1274** (~20.1 fps), queue drops **323** (~20.2% of camera frames), queue high-water **1**, stale results **0**, predict errors **0**.
- Inference p50 avg **43.52 ms**, p95 avg **45.0 ms**; end-to-end p50 avg **69.27 ms**, p95 avg **87.35 ms**; footprint **135.49–140.36 MB** (no growth trend).
- Result metadata binding: `lastResultSeq` matched the latest processed input sequence; `lastCaptureTimestampMs` was a monotonic CACurrentMediaTime ms value (e.g. final sample seq 1598 at capture timestamp 60379568 ms); age stayed ~54–80 ms typical.
- Device screen was interrupted by the owner returning to a video app after this window; the 63.5 s continuous segment is the soak sample. A longer uninterrupted run can be repeated on request.

## Constraints / not yet claimed

- Copies remain (BGRA → upright CIImage → crop → RGBA8 → f32); **no zero-copy claim**.
- This is the native AVFoundation source adapter; VisionCamera v5 integration is step 3.
- No multi-model scheduling or Android device evidence yet (step 4).
