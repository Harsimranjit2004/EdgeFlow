# Face mesh example (real pretrained model)

A real, pretrained face mesh model running through EdgeFlow's public C ABI — and a
tiny React Native app that uses the same model through `@edgeflow/react-native`.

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

The upstream module returns two tensors (landmarks `[1,468,3]` and a presence logit
`[1,1]`); EdgeFlow's C ABI exposes one input and one output tensor, so
`scripts/export_facemesh.py` wraps it as `FaceMeshEdgeFlow`:

| Tensor | Shape | Dtype | Meaning |
|---|---|---|---|
| input | `[1, 3, 192, 192]` | float32 | RGB in `[0, 1]`, channels-first, square face crop with ~25 % margin (a face detector supplies the crop) |
| output | `[1, 1405]` | float32 | `output[0..1403]` = 468 × (x, y, z) landmarks in 192-crop pixels, MediaPipe canonical order; `output[1404]` = face-presence probability (`sigmoid` of the logit) |

## Reproduce

```bash
# 1. install export toolchain (once)
.venv/bin/python -m pip install executorch==1.5.0
# 2. fetch weights (not committed)
mkdir -p ci-out/facemesh
curl -L -o ci-out/facemesh/face_mesh_192x192.pt \
  https://github.com/yakhyo/mediapipe-face-mesh-onnx/releases/download/weights/face_mesh_192x192.pt
# 3. export model + fixtures (hash-checked)
.venv/bin/python scripts/export_facemesh.py
# 4. run the public-ABI gate
ctest --test-dir build -R EdgeFlowFaceMeshE2eTest --output-on-failure
```

## Evidence (host, 2026-12-21)

`EdgeFlowFaceMeshE2eTest` (`tests/conformance/test_facemesh_e2e.c`, C11, public
headers only, real ExecuTorch adapter):

* input spec `[1,3,192,192]` float32 / output spec `[1,1405]` float32
* all 1405 outputs within `atol=1e-3 rtol=1e-3` of the eager PyTorch reference —
  observed `max_abs_error = 1.60e-4`; fixture input is a deterministic
  `torch.Generator(seed=0)` rand crop, so presence is near zero (`0.000118`) and
  landmarks are numerically (not semantically) meaningful — a real photo crop gives
  a real mesh
* second predict on the same input is bit-identical
* malformed input (`data_size = 4`) → `EF_INVALID_ARGUMENT`, no output published
* run time ~8 s on host arm64 (portable kernels, CPU)

## React Native example app

`examples/facemesh-rn-app/` — a tiny Expo/React Native screen that loads
`facemesh.pte` via `@edgeflow/react-native`, checks the input/output contract and
shows landmark #1 plus the face-presence probability. See its README for the
development-build steps and current limitations (native module glue and mobile
ExecuTorch runtime are not yet in the mobile packages).

## iPhone (physical device) run

The example app `examples/facemesh-rn-app/` ran the same `facemesh.pte` on a physical **iPhone 18 Pro
(iOS 27.0.1)** on 2026-12-21 through `@edgeflow/react-native` → `EdgeFlowModule.mm` (15 promise
methods over the C ABI) → `libedgeflow_runtime.a` (EdgeFlow core + ExecuTorch adapter + builtin
resolver) → prebuilt ExecuTorch 1.5.0 iOS runtime + `kernels_optimized`:

* blank mid-gray crop: `Status: Done`, 468 landmarks (1405 float32 values), presence `0.0000`;
* live front-camera frame (`expo-camera`, centre-cropped 192×192 RGB in native `preprocessImage`):
  **`Done — face detected`**, landmark #1 `x=81.48 y=112.90 z=-16.92`, **presence `0.9998`**.

Evidence: `docs/evidence/w8/ios-device-rn-facemesh.log`, `ios-device-rn-facemesh.png`,
`ios-device-camera-facemesh.png`; decisions in `docs/decisions/ADR-0016-ios-native-module.md`.

## Native live filter on iPhone

`EdgeFlowCameraView` (`native/ios/EdgeFlowCameraView.mm`, React Native view) runs the complete loop
natively — no JPEG, no base64, no JS bridge per frame:

`AVCaptureSession (front, 640×480 BGRA, 30 fps)` → CoreImage upright + mirrored frame → Vision face
box → 1.5× square crop → 192×192 RGB float32 → `ef_predictor_predict` (EngineFlow C ABI, ExecuTorch 1.5.0,
`facemesh.pte`) → 468 landmarks → native `CAShapeLayer` contours + dots over the preview, with a HUD
showing fps, presence, Vision status and crop size.

Measured on the physical iPhone 18 Pro (iOS 27.0.1, 2026-12-21): **20.7 fps**, mesh presence
**1.000**, overlay aligned on the face (`docs/evidence/w8/ios-device-native-live-filter.png`) — about
10× the JS-loop path (499 ms/frame ≈ 2 fps, kept as the facade contract path).

## Limits

* The wrapper flattens the two upstream outputs into one tensor because ABI v1 is
  single-input/single-output; consumers map `output[0..1403]` to `(468, 3)` and
  `output[1404]` to presence.
* `bindings/ios` and `bindings/android` still embed the standalone core (`NOT_FOUND` for model
  creation); the iOS run above uses the example app's separate runtime archive + ExecuTorch 1.5.0
  prebuilt slices. Android real-model E2E is not implemented yet.
* Landmark semantics (which index is nose/lip/etc.) follow MediaPipe's canonical
  face mesh index lists — no extra mapping is shipped here.
