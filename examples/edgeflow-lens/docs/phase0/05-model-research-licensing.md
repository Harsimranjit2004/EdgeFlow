# 5. Model Research & Licensing Report

Downloaded originals are in `~/Desktop/edgeflow-face-lab/mock-backend/upstream/` (gitignored);
checksums match provenance records in that folder's `README.md`.

## Selected / downloaded candidates

| Candidate | Official source | License (code/weights) | Format / size | Contract / notes | EdgeFlow fit | Status/recommendation |
|---|---|---|---|---|---|---|
| MediaPipe Face Mesh (468 landmarks) | https://github.com/yakhyo/mediapipe-face-mesh-onnx/releases/download/weights/face_mesh_192x192.pt (Google MediaPipe weights, Apache-2.0) | Apache-2.0 | PyTorch 2.3 MB original; exported `.pte` 2.47 MB `01a62af2…` | `[1,3,192,192] f32 RGB [0,1]` → `[1,1405]` (468×3 + presence) | **Ready** (package 2.2.0) | **Choose** for Phase 1 face filters |
| DeepLabV3 MobileNetV3-Large | https://download.pytorch.org/models/deeplabv3_mobilenet_v3_large-fc3c493d.pth | BSD-3-Clause (torchvision weights) | `.pth` 42 MB; EdgeFlow `.pte` exists (42 MB) | `[1,3,520,520]` → 21-class logits | **Export ready**, needs generic camera/render path + runtime benchmark | Evaluate vs LRASPP; use on-demand/Phase 2 background |
| LRASPP MobileNetV3-Large | https://download.pytorch.org/models/lraspp_mobilenet_v3_large-d234d4ea.pth | BSD-3-Clause | `.pth` 12 MB; `.pte` export needed | `[1,3,520,520]` → 21 classes (faster than DeepLab) | Export needed; candidate for live blur | **Preferred benchmark candidate** for real-time background |
| SSDLite320 MobileNetV3-Large | https://download.pytorch.org/models/ssdlite320_mobilenet_v3_large_coco-a79551df.pth | BSD-3-Clause | `.pth` 13 MB; `.pte` export needed | 320×320 COCO boxes/scores/labels | Export needed; broad object categories | Phase 2 detector (person/object boxes) |
| MobileNetV3-Small / Large | https://download.pytorch.org/models/mobilenet_v3_small-047dcff4.pth / `mobilenet_v3_large-5c1a4163.pth` | BSD-3-Clause | `.pth` 9.8 / 21 MB; `.pte` export needed | ImageNet 1000 classes | Export needed; scene hints/photo coach | Phase 2; prefer Small on-device |
| MediaPipe Face/Hand/Pose/Holistic Landmarker | Google AI Edge MediaPipe model cards | Apache-2.0 code/weights (verify each model card) | `.task`/`.tflite` | landmark tensors; not ExecuTorch-native | Conversion path not established | Use platform-native Vision/ML Kit initially; benchmark vs Holistic only if one portable model is chosen |
| MediaPipe Image Segmenter | Google AI Edge model card | Apache-2.0 (verify weights) | `.tflite` | person/background categories | TFLite conversion not established | Platform-native for now; EdgeFlow via LRASPP/DeepLab exports |
| EfficientDet-Lite0 | TensorFlow Lite Model Maker/Model Zoo | Apache-2.0 (verify model card) | `.tflite`, ~4.4 MB | object boxes | TFLite conversion not established | Compare with SSDLite after conversion; not primary |
| MobileViT-XXS | Apple/ml-cvnets | Apple sample-code license / verify weights terms | PyTorch/CoreML | classifier | License/export review needed | Research only until cleared |
| Depth Anything V2 Small | https://github.com/DepthAnything/Depth-Anything-V2 | Verify code/weights license (commercial use unclear) | PyTorch `.pth` | monocular depth | Large/slow; export plan required | On-demand/Phase 4 only after license clearance |
| MobileSAM | https://github.com/ChaoningZhang/MobileSAM | Apache-2.0 code; verify weights/third-party SAM terms | PyTorch | promptable segmentation; interactive only | Not for continuous live inference | Platform Vision subject cutout first; MobileSAM only for studio after legal review |
| MobileCLIP | Apple/ml-mobileclip | Research/non-commercial terms apply to weights | CoreML? | image-text embeddings | **Do not ship** until commercial permission confirmed | Blocked; find commercially licensed embedding model (e.g. open CLIP variants with confirmed license) or omit visual semantic search |
| OCR (Apple Vision/VisionKit, ML Kit) | Apple/Google platform docs | Platform terms | platform APIs | text/barcodes/documents | Not EdgeFlow core | Use platform-native, label clearly; portable OCR only if a cleared model is exported |
| Image quality blur/sharpness | Platform Vision (blur, sharpness, face capture quality) / lightweight quality model | Platform; model TBD | platform metrics | measured values only | No EdgeFlow model yet | Photo Coach uses measurable platform signals first; no invented scores |

## Licensing conclusions
- Commercial-safe for immediate use: FaceMesh (Apache-2.0), DeepLabV3/LRASPP/SSDLite/MobileNetV3 (BSD-3).
- Must confirm weights/model-card terms before shipping: MediaPipe `.task` model cards, Depth Anything V2, MobileSAM weights, any embedding model.
- **Blocked for commercial product:** MobileCLIP weights until explicit commercial permission; no face recognition/emotion models.
- Record attribution/manifest license fields; bundle FaceMesh license text in app notices; do not assume repo code license covers weights.

## Benchmark plan (per model)
On named iPhone 18 Pro (and Android when attached), Release build: cold/warm load time, input preprocessing, inference p50/p95/p99 over ≥100 valid runs, peak memory, thermal state after 60s, output stability, size on disk. Compare LRASPP vs DeepLabV3 on same frame set for quality/latency/memory; compare individual Face/Hand/Pose vs Holistic only after portable conversion exists.