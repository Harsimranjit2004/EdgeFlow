# Examples

Small, runnable examples that use EdgeFlow as a **product** — the approved public C ABI
(`core/include/edgeflow/*.h`, 21 `ef_*` functions) with the ExecuTorch adapter behind it — rather than
the internal test harnesses.

| Example | What it shows | Where |
|---|---|---|
| **FaceMesh on iPhone** (real pretrained model) | Real MediaPipe Face Mesh (468 3D landmarks) exported to ExecuTorch `.pte`, run through EdgeFlow: host C11 conformance test, React Native JS facade path, and a native live camera view at ~21 fps on a physical iPhone | [`facemesh-rn-app/`](facemesh-rn-app/README.md) · full write-up: [`docs/examples/face-mesh.md`](../docs/examples/face-mesh.md) |
| **Large-workload exports** (experimental) | ResNet-50 (98 MB `.pte`) and DeepLabV3-MobileNetV3 (42 MB `.pte`) export scripts + fixture metadata; not yet gated (Debug portable kernels too slow) | [`docs/examples/large-workloads.md`](../docs/examples/large-workloads.md) |

## FaceMesh example at a glance

* **Model**: MediaPipe Face Mesh (468 landmarks), real pretrained weights (Apache-2.0, Google
  MediaPipe via the `yakhyo/mediapipe-face-mesh-onnx` PyTorch port), wrapped as a single
  `[1, 1405]` float32 output for ABI v1: `468 × (x, y, z)` + face-presence probability.
* **EdgeFlow path**: app/UI → native module or native view → public `ef_*` C ABI →
  `libedgeflow_runtime.a` (EdgeFlow core + W3 ExecuTorch adapter + builtin resolver) →
  ExecuTorch 1.5.0 iOS runtime (`executorch`, `kernels_optimized`, `threadpool` prebuilt slices).
* **Verified** (2026-12-21, physical iPhone 18 Pro, iOS 27.0.1):
  * host public-ABI gate: 1405/1405 outputs vs eager PyTorch, `max_abs_error = 1.6e-4`
    (`EdgeFlowFaceMeshE2eTest`, C11, public headers only);
  * native live pipeline: **20.7 fps**, face-presence **1.000**, 468-landmark mesh aligned on the
    face (AVCaptureSession → CoreImage → Vision face crop → `ef_predictor_predict` → native overlay);
  * JS facade path (`@edgeflow/react-native` + `EdgeFlowModule.mm`): 499 ms/frame (≈2 fps),
    presence 0.9998 on a captured real face.
* **Evidence**: `docs/evidence/w8/ios-device-rn-facemesh.log` +
  `ios-device-rn-facemesh.png`, `ios-device-camera-facemesh.png`, `ios-device-mesh-overlay.png`,
  `ios-device-native-live-filter.png`.
* **Decisions**: `docs/decisions/ADR-0016-ios-native-module.md`.
* **Scope**: example only — it does not change the public C ABI, does not alter the shipped
  `bindings/ios` / `bindings/android` packages (which still embed the standalone core), and Android
  is not implemented yet.

## SDK v2 reference demo

- `examples/sdk-demo/` — `@harsimranjit2004/edgeflow-sdk-demo` (private, not published) exercises every public SDK v2 value/class/method through the host mock async native-module contract; see its README.
