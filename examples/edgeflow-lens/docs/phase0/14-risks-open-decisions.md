# 14. Risks & Unresolved Decisions

## Top risks
1. **SDK surface gap** — published 2.2.0 has M0 + FaceMesh reference view only; M1–M10 public bindings and
   generic camera/frame/segmentation APIs are absent. Mitigation: honest phased integration, platform-native
   fallbacks labeled, prioritize package 2.2 generic native frame/predictor + render hooks.
2. **Android missing** — no native Android module/device evidence; package iOS-only. Mitigation: iOS-first,
   keep TS/UI/contracts portable; schedule Android after hardware/module.
3. **Model format/conversion** — EdgeFlow runs ExecuTorch `.pte`; MediaPipe `.task`/`.tflite`, ONNX not
   directly runnable. Mitigation: choose PyTorch-exportable models (LRASPP/DeepLabV3/SSDLite/MobileNetV3),
   build export scripts + fixtures; platform-native fallback where conversion is heavy.
4. **Licensing** — MobileCLIP weights research terms; Depth Anything V2/MobileSAM/MediaPipe model cards need
   document review; model weights license separate from code. Mitigation: cleared-model allowlist; license
   files in manifests; legal review before store.
5. **Performance/thermal on device** — segmentation + face + rendering can exceed frame budget; current
   FaceMesh pilot ~40–45 ms inference / ~20 fps processed. Mitigation: budgets, latest-only queue, one
   in-flight, adaptive frequency, compare LRASPP vs DeepLabV3 on device; depth on-demand.
6. **Privacy mistakes** — frames/landmarks accidentally logged or uploaded; gallery profiles. Mitigation:
   privacy allowlist tests, no image content in diagnostics, user-controlled analysis/delete, no identity/emotion.
7. **Video/rendering complexity** — native video pipeline, frame order, audio, cancellation, memory;
   high effort. Mitigation: defer to Phase 4; bounded queues/timestamps first.
8. **App stack decision** — RN/Expo+native modules vs pure SwiftUI/Kotlin; affects rendering/video perf and
   reuse of existing TS/app work. Mitigation: Phase 1 prototype uses RN/Expo + native view; benchmark
   camera/effects; revisit native SwiftUI only if GPU/video constraints require.
9. **Store trust** — app-level sha256 verification is not EdgeFlow M1/M2 trust. Mitigation: label clearly,
   integrate M2 when exported; never claim signed registry verification now.

## Open decisions for review
- Approve iOS-first RN/Expo + native module stack (recommended) vs native SwiftUI app.
- Approve LRASPP as primary real-time segmentation model to export/benchmark (DeepLabV3 as quality baseline).
- Approve Phase 1 face-filter scope (which 3–5 filters, snapshot capture yes/no) and whether multi-face is Phase 1 or 2.
- Approve platform-native fallback policy for OCR/segmentation/photo-coach in Phase 1/2, with clear labeling.
- Decide which commercially licensed embedding model to evaluate for visual search/Smart Memories (MobileCLIP blocked).
- Decide model artifact distribution host (local mock now; HTTPS CDN later) and storage quota/default.
- Approve next EdgeFlow package release scope: generic native camera/frame + predictor branch + render hook + model export scripts.