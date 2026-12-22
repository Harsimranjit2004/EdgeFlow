# 8. Platform Integration Plan

## Recommended app stack
**React Native/Expo (TypeScript) + native Swift/ObjC++ iOS module, iOS-first**:
- Reuses published `@harsimranjit/edgeflow-sdk@2.2.0` plugin/native module and existing `edgeflow-face-lab` UI/code.
- Camera preview/overlay/perf-critical rendering stay in native views (no JS per-frame bridge).
- Product UI (Camera modes, Discover, Create, Gallery, Models) is React Native for rapid polished iterations; native modules for camera, rendering, Photo Coach/segmentation/OCR bridges.
- Android port keeps TS domain/UI and adds Kotlin/JNI native module + CameraX/ML Kit when device is available.
- Alternative (only if RN native constraints block video/GPU composition): native SwiftUI iOS + Kotlin Compose Android with shared TS/JSON manifests/documented EdgeFlow semantics. Decide after Phase 1 camera/filters prototype benchmark.

## iOS integration
- Minimum iOS 17.0 (package plugin sets target); Expo custom development build via `npx expo prebuild --platform ios`; no Expo Go.
- Camera: package FaceMesh native view for Phase 1 face filters; AVFoundation/CoreImage/Metal for capture/renderer extensions; permissions only on user Start; camera/mic indicator; interruption/background handling on native lifecycle.
- Platform ML: Vision/VisionKit OCR, QR/barcodes, subject lifting, face capture quality, person segmentation; label platform-native in diagnostics.
- Storage: app-private Documents/Application Support; pack manifest/artifacts; user gallery exports via Photos/UIDocumentPicker.
- Model delivery: mock backend local HTTP (dev) / HTTPS CDN later; ATS exception only for local dev, not production; no inference backend.

## Android integration (later, requires physical device)
- API 26+ proposal; Kotlin/Compose, CameraX + MediaCodec + GL/Compose; ML Kit OCR/segmentation/QR; EdgeFlow Android native module must be built/packaged and device-verified (currently missing).
- Same pack manifests/contracts; no Android claims until named device evidence.

## Backend (optional, non-inference)
- Mock catalog server now for manifests/artifact downloads; later static/CDN HTTPS. No user images uploaded; no account required; optional anonymous catalog fetch; offline after install.

## Development/build pipeline
- iOS: Exact-pin npm SDK, lockfile integrity checks, prebuild plugin, Release archive for device evidence (Debug Metro UI-only not performance evidence), typecheck/tests.
- Manifest verification tests, pack lifecycle state tests, model export fixtures; physical device test matrix (docs 13).