# EdgeFlow FaceMesh example app (React Native / Expo, iOS)

A small, complete example that runs a **real pretrained face mesh model** through EdgeFlow on a
physical iPhone: 468 3D landmarks, live camera, native mesh overlay at ~21 fps.

> Example scope only — it does not change the public C ABI and does not touch the shipped
> `bindings/ios` / `bindings/android` packages. Full write-up:
> [`docs/examples/face-mesh.md`](../../docs/examples/face-mesh.md); decisions:
> [`ADR-0016`](../../docs/decisions/ADR-0016-ios-native-module.md).

## Model

| Item | Value |
|---|---|
| Model | MediaPipe Face Mesh (468 3D landmarks), PyTorch port by Yakhyokhuja Valikhujaev — Apache-2.0; weights: Google MediaPipe, Apache-2.0 |
| Upstream | https://github.com/yakhyo/mediapipe-face-mesh-onnx (`face_mesh_192x192.pt`, sha256 `58895dac…`, not committed) |
| EdgeFlow artifact | `assets/models/facemesh.pte` (2,470,068 bytes, ExecuTorch 1.5.0), built by `scripts/export_facemesh.py` |
| Input | `[1, 3, 192, 192]` float32 RGB in `[0, 1]` — square face crop, ~25 % margin per side |
| Output | `[1, 1405]` float32 = 468 × (x, y, z) landmarks in 192-crop pixels + face-presence probability |
| Facade | this repo's `@edgeflow/react-native` (`file:../../bindings/react-native`) |

## How it works

Two paths over the **same EdgeFlow runtime** (`libedgeflow_runtime.a` = EdgeFlow core + W3
ExecuTorch adapter + builtin resolver, linked with the official prebuilt ExecuTorch 1.5.0 iOS slices
`executorch`, `kernels_optimized`, `threadpool`):

**1. Native live pipeline (what the app runs; ~21 fps, verified on iPhone 18 Pro)**

```
App.js → <EdgeFlowCameraView> (native view, native/ios/EdgeFlowCameraView.mm)
  AVCaptureSession front 640×480 BGRA @30 fps
  → CoreImage upright + mirrored frame (matches the front preview)
  → Vision VNDetectFaceRectanglesRequest → 1.5× square face crop (centre fallback)
  → CIContext 192×192 RGBA → channels-first RGB float32 [0,1]
  → EdgeFlow public C ABI: ef_engine_create / ef_predictor_create (once) / ef_predictor_predict
  → ExecuTorch 1.5.0 (facemesh.pte) → 468 landmarks + presence (light temporal smoothing)
  → native CAShapeLayer contours + landmark dots → HUD (fps · mesh presence · Vision face · crop px)
```

No JPEG, no base64, no JS bridge per frame. Measured HUD on the device:
`native live · 20.7 fps · mesh 1.000 · Vision face · crop 246px`.

**2. JS facade path (kept as the `@edgeflow/react-native` contract path; ~2 fps)**

```
App / edgeflowNative.js (base64 Float32Array bridge adapter)
  → EdgeFlowModule.mm (RCTBridgeModule "EdgeFlow", 15 promise methods over ef_*)
  → same libedgeflow_runtime.a → ExecuTorch 1.5.0
```

Used for the exported-facade flow (`createEngine` / `createPredictor` / `inputSpec` / `predict` /
`close`) and `preprocessImage` (Vision crop of a captured frame). Measured: 499 ms/frame, presence
0.9998 on a real captured face.

## Files

| Path | Role |
|---|---|
| `App.js` | hosts `<EdgeFlowCameraView>` + camera permission prompt (no per-frame JS) |
| `native/ios/EdgeFlowCameraView.mm` | native live pipeline: AVCaptureSession → CoreImage → Vision → EdgeFlow C ABI → overlay + HUD |
| `native/ios/EdgeFlowModule.mm` | `RCTBridgeModule` "EdgeFlow": 15 promise methods + Vision image preprocess, all over `ef_*` |
| `edgeflowNative.js` | JS adapter for the facade contract (base64 typed arrays, numeric error payloads, Vision crop metadata) |
| `plugins/withSceneLifecycle.js` | `UIScene` lifecycle adoption (iOS 26+/27 SDK requirement) |
| `plugins/withIosDeploymentTarget.js` | pins Pod targets to iOS 17.0 (react-native-svg 12.4 < Xcode 27 min 15.0) |
| `plugins/withEdgeFlowNative.js` | copies native sources + `facemesh.pte`, adds header paths and `$(PLATFORM_NAME)`-keyed linker flags |
| `scripts/build-ios-runtime.sh` | fetches sha256-pinned ExecuTorch 1.5.0 slices, builds `libedgeflow_runtime.a` for device + simulator |
| `scripts/prepare-model.sh` | exports `models/facemesh.pte` if missing and copies it to `assets/models/` |
| `metro.config.js` | watches the file-linked `bindings/react-native` package |
| `app.json`, `package.json`, `index.js`, `babel.config.js` | Expo config (`com.harsimranjit.edgeflowfacemesh`), deps, entry |
| `assets/models/README.md` | explains the generated, gitignored `.pte` |
| `DEVICE_TUTORIAL.md` | iPhone setup walkthrough (trust, Developer Mode, Apple ID, signing) |

## Build and run on iPhone

```bash
cd examples/facemesh-rn-app
npm install                                          # links @edgeflow/react-native
npm run prepare-model                                # stages assets/models/facemesh.pte (hash printed)
npm --prefix ../../bindings/react-native run build   # builds facade dist/ for Metro
bash scripts/build-ios-runtime.sh                    # EdgeFlow iOS runtime + ExecuTorch 1.5.0 slices (uses .venv)
npx expo prebuild --clean --platform ios

cd ios
# add your Team ID + device UDID (see DEVICE_TUTORIAL.md); requires an Apple ID in Xcode
xcodebuild -workspace EdgeFlowFaceMesh.xcworkspace -scheme EdgeFlowFaceMesh -configuration Debug \
  -destination 'platform=iOS,id=<DEVICE_UDID>' -allowProvisioningUpdates \
  DEVELOPMENT_TEAM=<TEAM_ID> -derivedDataPath build/DerivedData build

xcrun devicectl device install app --device <DEVICE_UDID> \
  build/DerivedData/Build/Products/Debug-iphoneos/EdgeFlowFaceMesh.app
xcrun devicectl device process launch --terminate-existing --device <DEVICE_UDID> \
  com.harsimranjit.edgeflowfacemesh
```

Metro is only needed to serve `App.js` (in another terminal): `npx expo start --port 8081 --clear`.
The camera permission is requested on first launch; the native view starts its session when it
enters the window and stops when it leaves.

## Verified evidence (physical iPhone 18 Pro, iOS 27.0.1, 2026-12-21)

| What | Result | Evidence |
|---|---|---|
| Host public-ABI gate | 1405/1405 vs eager reference, `max_abs_error = 1.6e-4` | `ctest -R EdgeFlowFaceMeshE2eTest` |
| JS facade, blank crop | `Done`, 1405 floats, presence 0.0000 | `docs/evidence/w8/ios-device-rn-facemesh.{log,png}` |
| JS facade, camera capture | `Done — face detected`, presence 0.9998 | `docs/evidence/w8/ios-device-camera-facemesh.png` |
| JS loop overlay | 33 frames at 499 ms/frame, stable mesh | `docs/evidence/w8/ios-device-mesh-overlay.png` |
| Native live pipeline | **20.7 fps, presence 1.000, mesh aligned on face** | `docs/evidence/w8/ios-device-native-live-filter.png` |
| EdgeFlow actually linked | `EdgeFlowFaceMesh.debug.dylib` exports `_ef_engine_create`, `_ef_predictor_create`, `_ef_predictor_predict`, `_ef_buf_data`, `_ef_buf_release`, `_ef_predictor_destroy`, `_ef_engine_destroy` (101 `ef_*` symbols) and `edgeflow::adapter::executorch::ExecuTorchAdapter` symbols | `nm` on the built app |

## Limits

* Android native module (`EdgeFlowModule.kt` / camera view) is not implemented — Android builds
  stop at the facade's `Native module unavailable` message and G15 (physical Android) is still
  Unverified in the M0 gate.
* **Expo Go cannot run this app** — custom native code requires a development build.
* `bindings/ios` and `bindings/android` still ship the standalone core; only this example links the
  ExecuTorch runtime.
* iOS 17.0 is required for the linked ExecuTorch 1.5.0 slices (pods and app target are pinned to
  17.0).
* Device backend is CPU portable kernels (backend reported unknown); memory/thermal metrics were
  not captured.
* The mesh needs a visible, upright face; Vision face detection supplies the crop (centre crop
  fallback when no face is found). Landmarks use MediaPipe's canonical ordering; no iris or
  triangle topology beyond the drawn contours is exposed.

## Model attribution

Architecture vendored untranslated at `scripts/third_party/facemesh_model.py` with
`scripts/third_party/FACEMESH_LICENSE.txt`. Weights are Google MediaPipe's (Apache-2.0) via
Yakhyokhuja Valikhujaev's PyTorch port; the checkpoint is **not** committed to this repository —
download it and verify sha256
`58895dacbe3f6a06ed3c5ac766203c9334a53be111f65b4288fdf2afce9cbbe3` (see
`docs/examples/face-mesh.md`).
