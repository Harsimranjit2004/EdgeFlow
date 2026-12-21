# Face mesh example (real pretrained model, iPhone + host)

**Status: example complete (2026-12-21).** A real pretrained face mesh model — MediaPipe Face Mesh
(468 3D landmarks) — exported to ExecuTorch and run through **EdgeFlow's approved public C ABI**:
on the host as a C11 conformance gate, and on a physical iPhone as a live camera filter.

It is an example, not a product change: the public C ABI is untouched, and the shipped
`bindings/ios` / `bindings/android` packages still embed the standalone core. Decisions:
[`ADR-0016`](../decisions/ADR-0016-ios-native-module.md); app docs:
[`examples/facemesh-rn-app/README.md`](../../examples/facemesh-rn-app/README.md).

## Model

| Item | Value |
|---|---|
| Model | MediaPipe Face Mesh, 468 3D landmarks (canonical MediaPipe topology and ordering) |
| Source | PyTorch port by Yakhyokhuja Valikhujaev — https://github.com/yakhyo/mediapipe-face-mesh-onnx (Apache-2.0); weights are Google MediaPipe's (Apache-2.0) |
| Weights | `face_mesh_192x192.pt`, 2,459,331 bytes, sha256 `58895dacbe3f6a06ed3c5ac766203c9334a53be111f65b4288fdf2afce9cbbe3` (not committed; download from the upstream release) |
| Architecture | vendored untranslated at `scripts/third_party/facemesh_model.py`, licence at `scripts/third_party/FACEMESH_LICENSE.txt` |
| Params / export | 604,685 parameters; `models/facemesh.pte` 2,470,068 bytes (ExecuTorch 1.5.0, portable kernels, float32) |
| Fixtures | `models/facemesh_input.f32` (442,368 B), `models/facemesh_expected.f32` (5,620 B), `models/facemesh_fixture.json` (hashes, shapes, versions) |

## Contract as seen by EdgeFlow

The upstream module returns two tensors (landmarks `[1,468,3]` and a presence logit `[1,1]`);
EdgeFlow's C ABI exposes one input and one output tensor, so `scripts/export_facemesh.py` wraps it
as `FaceMeshEdgeFlow`:

| Tensor | Shape | Dtype | Meaning |
|---|---|---|---|
| input | `[1, 3, 192, 192]` | float32 | RGB in `[0, 1]`, channels-first, square face crop with ~25 % margin per side (a face detector supplies the crop) |
| output | `[1, 1405]` | float32 | `output[0..1403]` = 468 × (x, y, z) landmarks in 192-crop pixels, MediaPipe canonical order; `output[1404]` = face-presence probability (`sigmoid` of the logit) |

## What ships where

| Path | Role |
|---|---|
| `scripts/export_facemesh.py` | hash-checks the upstream weights, wraps the two outputs into `[1,1405]`, exports `models/facemesh.pte` + deterministic fixtures |
| `scripts/third_party/facemesh_model.py`, `FACEMESH_LICENSE.txt` | vendored upstream architecture + licence (Apache-2.0) |
| `tests/conformance/test_facemesh_e2e.c` | C11 public-header-only gate (`EdgeFlowFaceMeshE2eTest`) |
| `models/facemesh_fixture.json` | committed fixture metadata (hashes, shapes, versions) |
| `examples/facemesh-rn-app/` | React Native example: native live camera view (`EdgeFlowCameraView.mm`), JS facade path (`EdgeFlowModule.mm` + `@edgeflow/react-native`), plugins, build scripts |
| `examples/README.md` | examples index |
| `docs/evidence/w8/ios-device-*` | device logs + screenshots |
| `docs/decisions/ADR-0016-ios-native-module.md` | design decisions |

Generated, gitignored: `models/facemesh.pte`, `models/facemesh_*.f32`, `ci-out/et-swiftpm/`,
`ci-out/ios-runtime/`, `examples/facemesh-rn-app/{ios,android,node_modules,assets/models/*.pte}`.

## Reproduce

### Host gate (public C ABI)

```bash
# 1. export toolchain (once)
.venv/bin/python -m pip install executorch==1.5.0
# 2. weights (not committed; sha256 verified by the script)
mkdir -p ci-out/facemesh
curl -L -o ci-out/facemesh/face_mesh_192x192.pt \
  https://github.com/yakhyo/mediapipe-face-mesh-onnx/releases/download/weights/face_mesh_192x192.pt
# 3. export model + fixtures
.venv/bin/python scripts/export_facemesh.py
# 4. public-ABI gate
ctest --test-dir build -R EdgeFlowFaceMeshE2eTest --output-on-failure
```

### iPhone app (development build)

```bash
cd examples/facemesh-rn-app
npm install
npm run prepare-model
npm --prefix ../../bindings/react-native run build
bash scripts/build-ios-runtime.sh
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

Keep Metro running for `App.js`: `npx expo start --port 8081 --clear`. Device setup (trust, Developer
Mode, Apple ID) is in `examples/facemesh-rn-app/DEVICE_TUTORIAL.md`.

## Evidence

### Host (2026-12-21)

`EdgeFlowFaceMeshE2eTest` (`tests/conformance/test_facemesh_e2e.c`, C11, public headers only, real
ExecuTorch adapter):

* input spec `[1,3,192,192]` float32 / output spec `[1,1405]` float32
* all 1405 outputs within `atol=1e-3 rtol=1e-3` of the eager PyTorch reference — observed
  `max_abs_error = 1.60e-4`
* second predict bit-identical; malformed input (`data_size = 4`) → `EF_INVALID_ARGUMENT`, no output
* `ctest` 46/46; conformance lanes 12/12 × 4 (sanitizer lanes included)

### Physical iPhone 18 Pro (iPhone19,2, iOS 27.0.1)

| Run | Result | Evidence |
|---|---|---|
| JS facade (`@edgeflow/react-native` + `EdgeFlowModule.mm`), blank mid-gray crop | `Status: Done`, 468 landmarks (1405 floats), presence 0.0000 | `docs/evidence/w8/ios-device-rn-facemesh.log`, `ios-device-rn-facemesh.png` |
| JS facade, front-camera capture + Vision face crop | `Done — face detected`, landmark #1 x=81.48 y=112.90 z=-16.92, presence **0.9998** | `ios-device-camera-facemesh.png` |
| JS loop + SVG overlay | 33 frames at 499 ms/frame (~2 fps), stable mesh | `ios-device-mesh-overlay.png` |
| **Native live pipeline** (`AVCaptureSession → CoreImage → Vision crop → ef_predictor_predict → CAShapeLayer`) | HUD `native live · 20.7 fps · mesh 1.000 · Vision face · crop 246px`, mesh aligned on the face | `ios-device-native-live-filter.png` |

### Is EdgeFlow actually running the model? (yes — verified in the built app)

The native view contains no ExecuTorch code of its own: it calls the approved public C ABI

* `ef_engine_create` / `ef_engine_destroy`
* `ef_predictor_create` / `ef_predictor_warm` / `ef_predictor_predict` / `ef_predictor_destroy`
* `ef_buf_data` / `ef_buf_release`

and links `libedgeflow_runtime.a` (this repository's `core/src/**` + W3 ExecuTorch adapter +
`register_builtin_resolver`) against the prebuilt ExecuTorch 1.5.0 slices. Inspecting the built app
`EdgeFlowFaceMesh.debug.dylib` with `nm` shows the EdgeFlow API symbols (`_ef_engine_create`,
`_ef_predictor_create`, `_ef_predictor_predict`, `_ef_buf_data`, `_ef_buf_release`, …; 101 `ef_*`
symbols) and the adapter symbols
(`edgeflow::adapter::executorch::ExecuTorchAdapter::{load, warm, execute}`). The app's JS bridge
module (`EdgeFlowModule.mm`) is likewise a 1:1 mapping over the same `ef_*` entry points.

## Limits

* The wrapper flattens the two upstream outputs into one tensor because ABI v1 is single
  input/output; consumers map `output[0..1403]` to `(468, 3)` and `output[1404]` to presence.
* `bindings/ios` and `bindings/android` still embed the standalone core (`NOT_FOUND` for model
  creation); this example links its own runtime archive + ExecuTorch slices.
* Android native module / camera view is not implemented; M0 gate row G15 (physical Android) stays
  Unverified.
* iOS 17.0 minimum deployment target (ExecuTorch 1.5.0 slices + Pod overrides).
* Camera capture needs a visible upright face; Vision supplies the crop (centre fallback if no face).
* No device cold/warm load or memory/thermal metrics; backend reported unknown (CPU portable kernels).
