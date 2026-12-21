# EdgeFlow FaceMesh example app (React Native / Expo)

A deliberately tiny React Native app that runs a **real pretrained face mesh model**
through the `@edgeflow/react-native` facade.

| Item | Value |
|---|---|
| Model | MediaPipe Face Mesh (468 3D landmarks), PyTorch port by Yakhyokhuja Valikhujaev — Apache-2.0 (weights: Google MediaPipe, Apache-2.0) |
| Upstream | https://github.com/yakhyo/mediapipe-face-mesh-onnx (`face_mesh_192x192.pt`, sha256 `58895dac…`) |
| EdgeFlow model | `assets/models/facemesh.pte` (2,470,068 bytes), exported by `scripts/export_facemesh.py` |
| Input | `[1, 3, 192, 192]` float32 RGB in `[0, 1]` (square face crop, 25 % margin) |
| Output | `[1, 1405]` float32 = 468 × (x, y, z) landmarks in 192-crop pixels + face-presence probability |
| Package | this repo's `@edgeflow/react-native` (`file:../../bindings/react-native`) |

## Files

| Path | Role |
|---|---|
| `App.js` | one screen: **Run face mesh** button → engine → predictor → specs → predict → result block |
| `index.js`, `app.json`, `babel.config.js`, `package.json` | minimal Expo entry + config |
| `scripts/prepare-model.sh` | exports `models/facemesh.pte` if missing and copies it to `assets/models/` |
| `assets/models/README.md` | explains the staged `.pte` (generated, gitignored) |

## Run it on iPhone (development build)

```bash
cd examples/facemesh-rn-app
npm install                        # links @edgeflow/react-native from ../../bindings/react-native
npm run prepare-model              # stages assets/models/facemesh.pte (sha256 printed)
npm --prefix ../../bindings/react-native run build   # builds facade dist/ for Metro
bash scripts/build-ios-runtime.sh  # EdgeFlow iOS runtime + prebuilt ExecuTorch 1.5.0 slices
npx expo prebuild --clean --platform ios
cd ios
xcodebuild -workspace EdgeFlowFaceMesh.xcworkspace -scheme EdgeFlowFaceMesh -configuration Debug \
  -destination 'platform=iOS,id=<DEVICE_UDID>' -allowProvisioningUpdates \
  DEVELOPMENT_TEAM=<TEAM_ID> -derivedDataPath build/DerivedData build
xcrun devicectl device install app --device <DEVICE_UDID> \
  build/DerivedData/Build/Products/Debug-iphoneos/EdgeFlowFaceMesh.app
xcrun devicectl device process launch --terminate-existing --device <DEVICE_UDID> \
  com.harsimranjit.edgeflowfacemesh
```

Keep Metro running in another terminal: `npx expo start --port 8081 --clear`.

**Status (2026-12-21):** verified on a physical **iPhone 18 Pro (iOS 27.0.1)** — the app opens,
auto-runs the real MediaPipe Face Mesh (`facemesh.pte`, 468 landmarks) and shows **Status: Done**,
`468 landmarks (1405 float32 values)`, landmark #1 coordinates and the face-presence probability
(`0.0000` for the deterministic mid-gray input — blank gray is not a face).

How the pieces fit (ADR-0016):

* `edgeflowNative.js` — JS adapter: maps `NativeModules.EdgeFlow` to the W7-A04 native module
  contract, base64-encodes/decodes `Float32Array` payloads (the legacy bridge has no typed array),
  and maps rejections to numeric `{ code, message }`.
* `native/ios/EdgeFlowModule.mm` — legacy `RCTBridgeModule` named `EdgeFlow` with 15 promise methods,
  each one `ef_*` call; blocking work runs on the module's method queue.
* `plugins/withEdgeFlowNative.js` — adds the module source + bundled `facemesh.pte` and linker flags
  for `ci-out/ios-runtime/<platform>/` (EdgeFlow core + ExecuTorch adapter + resolver, prebuilt
  ExecuTorch 1.5.0 `executorch`, `kernels_optimized`, `threadpool`).
* `plugins/withSceneLifecycle.js` — `UIScene` lifecycle adoption required by iOS 26+/27 SDK at launch.
* `metro.config.js` — watches `bindings/react-native` (the file: linked package) and resolves
  `@edgeflow/react-native` to it.

**Still not implemented / limits:**

* Android native module (`EdgeFlowModule.kt`) is not written yet — Android builds stop at the
  facade's `Native module unavailable` state.
* **Expo Go cannot run this app** — custom native modules require a development build.
* `bindings/ios` and `bindings/android` still ship the standalone core; only this example links the
  ExecuTorch runtime.
* **Native live filter (recommended):** `native/ios/EdgeFlowCameraView.mm` — a React Native view
  (`EdgeFlowCameraView`) running AVCaptureSession front 640×480 @ 30 fps → CoreImage upright
  mirrored frame → Vision face box → 1.5× square crop → `CIContext` 192×192 RGB → EdgeFlow
  `ef_predictor_predict` (ExecuTorch 1.5.0, `facemesh.pte`) → 468 landmarks → native `CAShapeLayer`
  contours + dots over the preview, with a HUD (fps, presence, Vision status, crop px). No JPEG, no
  base64, no JS bridge per frame. Measured on the iPhone 18 Pro: **20.7 fps, mesh presence 1.000,
  aligned on the face** (`docs/evidence/w8/ios-device-native-live-filter.png`).
* JS facade path (kept as the `@edgeflow/react-native` contract path): `EdgeFlowModule.mm` with
  `expo-camera` + `takePictureAsync` loop (~499 ms/frame ≈ 2 fps) and SVG overlay.

## Host proof of the same model

The model itself is verified end-to-end on host through EdgeFlow's public C ABI:

```bash
.venv/bin/python scripts/export_facemesh.py         # writes models/facemesh.pte + fixtures
ctest --test-dir build -R EdgeFlowFaceMeshE2eTest    # 468 landmarks vs eager reference
```

`EdgeFlowFaceMeshE2eTest` compares all 1405 outputs against the eager PyTorch
reference (`atol=1e-3`, `rtol=1e-3`, observed max abs error `1.6e-4`), checks the
input/output specs, repeated-predict reproducibility and `EF_INVALID_ARGUMENT`
on malformed input. See `docs/examples/face-mesh.md`.
