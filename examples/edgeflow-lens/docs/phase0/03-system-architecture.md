# 3. System Architecture

```
┌─────────────────────────────────────────────────────────────┐
│ EdgeFlow Lens UI (consumer product)                        │
│ Camera · Discover · Create · Gallery · Models · Settings   │
│ Effect carousel, photo coach, lens scanner, studio, store  │
└───────────────────────▲─────────────────────────────────────┘
                        │ app feature logic (TS/Swift/Kotlin)
┌───────────────────────┴─────────────────────────────────────┐
│ App Domain Layer                                            │
│ FrameQueue/latest-only · effect composer · photo coach ·   │
│ lens scanner · gallery index · pack store · run history     │
└───────────┬─────────────────────────────┬───────────────────┘
            │ documented public SDK only  │ platform-native APIs
┌───────────▼─────────────┐     ┌─────────▼───────────────────┐
│ @harsimranjit/edgeflow- │     │ Apple Vision/VisionKit (iOS)│
│ sdk@2.2.x               │     │ ML Kit (Android)            │
│ M0 native facade        │     │ AVFoundation / CameraX      │
│ FaceMesh reference view │     │ Metal/Skia/CoreImage/GL     │
│ liveMetrics()           │     │ MediaCodec / AVAssetWriter  │
└───────────┬─────────────┘     └─────────────────────────────┘
            │ package native plugin (iOS now; Android later)
┌───────────▼─────────────────────────────────────────────────┐
│ EdgeFlow C ABI v1 + ExecuTorch runtime (inside package)     │
│ M0 verified; M1–M10 C ABI exist but JS bindings gated       │
└─────────────────────────────────────────────────────────────┘
            │ HTTP (metadata/artifacts only, never inference)
┌───────────▼─────────────────────────────────────────────────┐
│ Optional catalog/artifact service (mock now → CDN later)    │
│ manifests, licenses, sha256, effect-pack metadata, downloads│
└─────────────────────────────────────────────────────────────┘
```

## Layer rules
1. **Camera/platform** owns capture, permissions, lifecycle, native buffers; never leaks platform types into EdgeFlow core.
2. **Feature logic** owns UX decisions, degradation copy, effect composition policy; no SDK runtime policy reimplementation.
3. **Model management** owns per-pack lifecycle (download → verify sha256 → install → load → select → delete), storage quotas, compatibility checks; uses SDK model APIs when exported, otherwise app pack manager with explicit “not EdgeFlow trust” labeling.
4. **SDK facade** is the only EdgeFlow entry point; imports installed npm/package; no copied source or private native calls.
5. **Platform-native ML** is explicit (Vision OCR/QR/segmentation, ML Kit) and labeled in product/diagnostics.
6. **Rendering/composition** is app-side UI/GPU; EdgeFlow produces tensors/landmarks, app renders overlays/effects.

## Target frame workflow (when generic native camera API exists)
`camera frame → timestamp/sequence → bounded latest-frame queue (capacity 1, one in-flight) → model branch(es) → stale check → compose → render`.
Branches: FaceMesh, segmentation, detector, scene classifier. Multiple models only with demonstrated need and measured budget; otherwise sequential/on-demand.
- Current 2.2.0: only FaceMesh reference view implements this natively (its own package-local queue/metrics).
- Future EdgeFlow M5/M6/M7/M10 usage requires public bindings; until then app-side orchestration must **not** be called EdgeFlow scheduler/DAG/telemetry.

## Storage/data
- App-private model pack dir (`Documents/models/` or app support), manifests with sha256 pinned; no raw frames saved unless user captures a photo/video.
- Gallery index (captions/categories/embeddings) user-controlled and stored locally; delete clears row + derived file; no face identity names.
- Diagnostics counts only; optional local export of logs with no image content.

## Technologies (proposed)
- **iOS first** because package 2.2.0 native plugin + device evidence exists: SwiftUI/native camera/rendering or React Native/Expo + native modules. Recommendation: **React Native/Expo + Swift/ObjC++ native modules** to reuse existing package/plugin/TypeScript UI and iterate; use SwiftUI screens only if performance/rendering demands it. Final decision in doc 8.
- Android later: Kotlin/Compose + package native module; same TS domain logic if RN retained.
- Rendering: Metal/CoreImage (iOS) / OpenGL/Compose (Android) or native Skia; no JS per-frame bridge.