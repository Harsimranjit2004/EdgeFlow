# 7. EdgeFlow Integration Architecture

## Public package boundary (actual, 2.2.0)
Installed `@harsimranjit/edgeflow-sdk@2.2.0` exports:
- M0 facade: `createEdgeFlow`, `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun`, `EdgeFlowError`, `EdgeFlowStatus` (0–19), `RunState`, `statusNameFor`, `elementCount`, constants.
- `BUNDLED_FACEMESH_MODEL` (Apache-2.0, size 2,470,068, sha256 `01a62af2…ee8a`), `LIVE_REFERENCE_CAMERA_COMPONENT = "EdgeFlowCameraView"`.
- `capabilityReport()` (M0 verified, M1–M10 binding gated), `available/loadError`, `liveMetrics()`.
- iOS native plugin `app.plugin.js`: copies native module/view, headers, runtime archives, FaceMesh `.pte`, adds `NSCameraUsageDescription` and linker flags.
- Native view props: `paused`, `meshVisible`, `overlayStyle` (`outline|points|combined`); owns camera, latest-frame queue, inference, overlay, timestamps/sequence, stale discard, no-face clear, metrics.
- Native `getLiveStats` -> `liveMetrics()`: queueCapacity, camera/processed frames, queueDrops, highWater, depth, staleResults/threshold, predictErrors, lastResultSeq, captureTimestampMs, age, footprintMB, camera/infer/render FPS, infer/e2e p50/p95/p99, faceDetected, presence, streamState, lastError, samples.

## Integration rules
1. App imports package only; never copies EdgeFlow headers/source or calls private native symbols (`ef_*` directly). Only documented exports.
2. M0 sample inference uses facade `createEngine` → `createPredictor` → `inputSpec`/`outputSpec` → `warm` → `predict`/`predictViaRun`. Default adapter handles legacy base64 conversion internally.
3. Live camera today uses the package's reference FaceMesh view; app does not build its own EdgeFlow camera adapter until package exposes generic frame/stream API. App-side filters/rendering can be added via documented props/native renderer later.
4. M1/M2/M3 model metadata/trust/resolver: not exported. App pack manager verifies sha256/size/format locally and labels packs “app-verified, not EdgeFlow signed trust”; do not claim M1/M2.
5. M4–M10: no app code may label orchestration as EdgeFlow sessions/scheduler/DAG/streaming/telemetry/reliability. App orchestration (if any sequential M0 calls) is labelled app-side workflow. When public APIs ship, migrate one feature at a time with tests.
6. Platform-native features (Vision OCR/QR/segmentation, ML Kit) are separate adapter interfaces and shown as platform-native in Settings → Diagnostics.
7. Error mapping: use `EdgeFlowError.status/statusName/message`; map to product copy (model unavailable, unsupported format, busy, quota, runtime error) and never log raw frames/landmarks. No raw image content in diagnostics.

## Required package additions map (next releases)
| Feature | Needed public API / artifact | Owner |
|---|---|---|
| Generic live camera + model branches | public stream/source/packet API or documented native view factory accepting model/contract; generic frame ownership; sequence/timestamps | EdgeFlow mobile package team |
| Multi-model composition / DAG | public M6 binding (or documented multi-model pipeline API) + M5 admission metrics | EdgeFlow SDK team |
| Model store trust | M1/M2/M3 model lifecycle/verify/resolve + signed catalog manifest verification | EdgeFlow SDK team |
| Telemetry/reliability | M7/M9 public bindings; readable metrics/alarms | EdgeFlow SDK team |
| Android | native Android module + plugin + AAR; physical device evidence | EdgeFlow mobile team |
| Hand/pose/seg/det/classifier | exported `.pte` models + generic predictor input adapters + render hooks | Model/export + app teams |