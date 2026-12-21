# ADR-0016 — React Native iOS native module and ExecuTorch iOS runtime for the FaceMesh example

**Status:** Accepted (example-scope; does not change the public C ABI or the shipped W7 packages)
**Date:** 2026-12-21

## Context

W7-A04 left the React Native native module as a proposed target and the mobile packages embedded the
standalone core (no ExecuTorch), so the FaceMesh example app could open but only report
`Native module unavailable` / `NOT_FOUND`. To prove a real model on a physical iPhone (W8 gate rows
G14/G16/G17) we needed (a) a native module over the approved 21 `ef_*` functions, (b) an EdgeFlow
runtime static library that includes the W3 ExecuTorch adapter + builtin resolver, and (c) the
ExecuTorch iOS runtime and kernels.

## Decision

1. **ExecuTorch runtime** — use the official prebuilt ExecuTorch **1.5.0** Apple xcframeworks
   (`executorch`, `kernels_optimized`, `threadpool`) from
   `https://ossci-ios.s3.amazonaws.com/executorch/*-1.5.0.zip` with pinned sha256
   (`3a861b6f…`, `57016af2…`, `e036395e…` — the same archives `swiftpm-1.5.0` points at), fetched and
   staged by `examples/facemesh-rn-app/scripts/build-ios-runtime.sh` under `ci-out/` (not committed).
2. **EdgeFlow iOS runtime** — the same script compiles `core/src/**` + the ExecuTorch adapter +
   `register_builtin.cpp` from this repository for `iphoneos` and `iphonesimulator` arm64 into
   `ci-out/ios-runtime/<platform>/libedgeflow_runtime.a` (staged with `libexecutorch.a`,
   `libkernels_optimized.a`, `libthreadpool.a` under platform-neutral names).
3. **Native module** — `examples/facemesh-rn-app/native/ios/EdgeFlowModule.mm` is a legacy
   `RCTBridgeModule` named `EdgeFlow` (interop-compatible with the New Architecture) exposing the 15
   W7-A04 contract methods as promise methods; each maps to one `ef_*` call, handlers stay opaque
   numeric tokens, the builtin resolver is registered once, and blocking work runs on the module's
   method queue (never the JS thread). Tensor bytes cross the bridge as **base64** because the legacy
   bridge has no typed-array type; the app-level adapter `edgeflowNative.js` encodes/decodes
   `Float32Array` and maps rejections to `{ code, message }`.
4. **Config plugins** — `plugins/withSceneLifecycle.js` adopts the `UIScene` lifecycle (required when
   linked against the iOS 26+ SDK; without it UIKit kills the app at launch with
   `UIApplicationEvaluateRuntimeIssueForNoSceneLifecycleAdoption`), and
   `plugins/withEdgeFlowNative.js` copies the module source + `facemesh.pte` into the generated
   project, adds the source/resource and sets header search paths and linker flags. Linker paths are
   keyed by `$(PLATFORM_NAME)` with quoted pbxproj entries because `[sdk=…]` keys cannot be
   serialized by the xcode writer and unquoted `$(...)` entries break CocoaPods.
5. **Model staging** — `facemesh.pte` is bundled as an app resource; `createEngine` resolves a
   relative `storageRoot` to `Documents/<storageRoot>`, copies the bundled model there once and
   resolves relative model names against it.
6. **Camera input** — `expo-camera` (`CameraView`, front) captures a JPEG; the module method
   `preprocessImage` runs Apple Vision (`VNDetectFaceRectanglesRequest`) on the orientation-normalized
   image, picks the largest face, crops a square 1.5× its max side centred on the face
   (≈25 % margin per side), falls back to the centre square when no face is
   found, resizes to 192×192, converts to channels-first RGB float32 in `[0,1]` and returns the tensor
   plus the crop rect (pixels) and image size. The app maps landmarks from crop → image → aspect-fill
   preview (mirrored for the front camera) and draws MediaPipe contours (face oval, eyes, brows, lips,
   nose) plus landmark dots with `react-native-svg`.
7. **Live loop** — the app loops `takePictureAsync` (quality 0.25) sequentially with an 80 ms gap,
   keeping one engine/predictor open; ~2 fps on the iPhone 18 Pro (frame capture + Vision + mesh
   inference ≈ 500 ms). Auto-starts after `onCameraReady`; Start/Stop button toggles the loop.
8. **Pods deployment target** — `plugins/withIosDeploymentTarget.js` pins every Pod target to iOS
   17.0 (react-native-svg declares 12.4, below Xcode 27's 15.0 minimum; ExecuTorch slices are 17.0).
   Linker flags are appended without de-duplication so `-framework X` pairs stay aligned.
9. **Native live camera view** — `EdgeFlowCameraView.mm` (`RCTViewManager` "EdgeFlowCameraView")
   runs the whole loop natively: AVCaptureSession front 640×480 BGRA at 30 fps → CoreImage rotates +
   mirrors each frame to the upright selfie orientation (`LeftMirrored`) → Vision face box → 1.5×
   square crop → `CIContext` render 192×192 → channels-first RGB float32 → `ef_predictor_predict` on
   one engine/predictor created at session start → 468 landmarks (light temporal smoothing) → native
   `CAShapeLayer` contour/dot overlay in upright mirrored image space and a HUD label (fps, presence,
   Vision status, crop px). No JPEG, no base64, no JS bridge per frame. Verified on a physical
   iPhone 18 Pro (2026-12-21): **20.7 fps**, presence **1.000**, mesh aligned on the face. The JS
   facade path (`EdgeFlowModule.mm`) remains the fallback/tested contract path (499 ms/frame).

## Consequences

* Physical iPhone 18 Pro (iOS 27.0.1) ran the real MediaPipe Face Mesh through
  `@edgeflow/react-native` → `EdgeFlowModule.mm` → `libedgeflow_runtime.a` → ExecuTorch 1.5.0:
  status Done, 1405 float32 outputs, landmark #1 x=97.37 y=100.44 z=-25.58, presence 0.0000 on the
  deterministic mid-gray fixture input. Evidence: `docs/evidence/w8/ios-device-rn-facemesh.{log,png}`.
* Linker warns that `libkernels_optimized.a` objects target iOS 17.0 while the app targets 15.1; the
  device runs a newer OS, but the app target should be raised to 17.0 when the scaffold is finalized.
* No public header, export or status code changed; `bindings/ios` and `bindings/android` remain
  standalone-core packages, so G13 (Android real-model E2E) is still Unverified.
* The module is example-scope: it lives in `examples/facemesh-rn-app/`, not in the published
  `@edgeflow/react-native` package.
