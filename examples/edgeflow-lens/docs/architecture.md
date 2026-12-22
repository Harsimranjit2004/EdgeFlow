# EdgeFlow Lens — app architecture

React Native (Expo SDK 58, TypeScript) iOS-first app over the published
`@harsimranjit/edgeflow-sdk@2.2.0`. The app never copies EdgeFlow source, never includes
EdgeFlow headers and never calls `ef_*` or undocumented native methods; everything EdgeFlow goes
through the installed package's public exports.

```
┌──────────────────────────────────────────────────────────────────────┐
│ UI shell (App.tsx): Camera · Discover · Create · Gallery · Models    │
│ Settings gear → Diagnostics (SDK identity, metrics, licenses)        │
├──────────────────────────────────────────────────────────────────────┤
│ Feature logic                                                        │
│  CameraScreen   live AR preview, effect carousel, pause/resume       │
│  DiscoverScreen Photo Coach: choose photo → analysis → tips          │
│  CreateScreen   Face Effects Studio: effect + strength → PNG         │
│  GalleryScreen  local photos + creations (share / delete)            │
│  ModelScreen    effects & models store (verified pack download)      │
│  Diagnostics    live metrics, capability report, M0 check, licenses  │
├───────────────────────────────┬──────────────────────────────────────┤
│ EdgeFlow (public SDK only)    │ Platform-native / app-side           │
│  edgeflow.createEngine()      │  expo-image-picker (library/system   │
│  engine.createPredictor()     │   camera UI)                         │
│  predictor.warm()/predict()   │  expo-image-manipulator (crop/resize)│
│  edgeflow.liveMetrics()       │  jpeg-js (192×192 crop decode)       │
│  EdgeFlowCameraView (native   │  FaceEffectOverlay (RN views on     │
│   package view: AVFoundation  │   landmarks)                         │
│   → Vision crop → predict →   │  react-native-view-shot (PNG export) │
│   CAShapeLayer overlay)       │  expo-file-system (local storage)    │
│                               │  expo-sharing / expo-media-library   │
├───────────────────────────────┴──────────────────────────────────────┤
│ @harsimranjit/edgeflow-sdk@2.2.0 native plugin (iOS)                 │
│  EdgeFlowModule.mm + EdgeFlowCameraView.mm + prebuilt runtime        │
│  archives + bundled facemesh.pte                                     │
│  → EdgeFlow C ABI v1 → ExecuTorch 1.5.0 portable kernels             │
└──────────────────────────────────────────────────────────────────────┘
```

## Layer rules

1. **Camera / platform**: the live preview, its frame queue, permission handling, timestamps and
   stale-result discard live inside the package's native camera view. The app never receives
   frames or landmarks from it — only the `LiveMetrics` snapshot.
2. **Feature logic** owns product copy, effect choice, threshold tips, gallery and pack store. It
   does not re-implement EdgeFlow runtime policy and does not claim EdgeFlow M4–M10 features.
3. **Model management**: the Models tab downloads `.pte` packs to a `.part` file, checks exact byte
   size and SHA-256, then atomically moves the file into `Documents/models`; partial files are
   deleted on every failure path. This is **app-level** verification, not EdgeFlow M1/M2 trust
   (those bindings are gated in SDK 2.2.0) — the UI says so.
4. **SDK facade**: `src/edgeflow/sdk.ts` is the only EdgeFlow import site.
5. **Rendering**: native overlay for live AR (inside the package view); React Native views for
   still-photo effects; `react-native-view-shot` exports what is on screen.

## Live AR path (Camera tab)

```
AVCaptureSession (front, 640×480@30) → capacity-1 latest frame (one in flight)
  → Apple Vision face box → 192×192 RGB f32 crop → ef_predictor_predict (ExecuTorch)
  → 468 landmarks → CAShapeLayer mesh + selected filterStyle
  → app reads liveMetrics() every 500 ms for the no-face hint and error states
```

Lifecycle: the native view is mounted only after the user taps **Start camera** (permission
prompt happens then). Leaving the Camera tab or tapping **Stop** unmounts it, which stops the
session and releases pending frames, predictor and engine. Pause stops inference while preview
stays live and clears the overlay.

## Still-photo path (Discover / Create)

```
photo URI + dimensions (expo-image-picker)
  → expo-image-manipulator: centred square crop → resize 192×192 → JPEG base64
  → jpeg-js decode (useTArray, no Buffer) → RGBA 192×192
  → photoMath.toModelTensor: [1,3,192,192] f32 RGB [0,1]
  → edgeflow.createEngine({maxSessions:1, storageRoot:"models"})
    → createPredictor("facemesh.pte") → inputSpec check → warm() → predict()
    → close predictor + engine in finally
  → decodeModelOutput (468 × xyz + presence) → map to photo space
  → measureFace / measureImageStats → coach(tips)
  → RN overlay (FaceEffectOverlay) → view-shot PNG → gallery or share
```

Errors: every failure (missing native module, crop/encode failure, model load, contract mismatch,
predict failure) surfaces human copy; handles are closed in `finally`; nothing is logged or
uploaded. The 192×192 crop and output tensor are in-memory only.

## Storage layout (app-private)

```
Documents/
  models/                 # EdgeFlow engine storage root; bundled facemesh.pte staged here
    facemesh.pte          # copied from app bundle by the SDK on engine create
    <pack>.part           # in-flight download, deleted on failure
    <pack>.pte            # installed, verified pack
  lens/gallery/
    photo-<epoch>.jpg     # added from library / system camera
    creation-<epoch>.png  # exported from the Face Effects Studio
```

Deleting a gallery item removes the file. Uninstalling a pack removes its `.pte`. No cloud sync,
no account, no analytics.

## Failure and degradation matrix

| Situation | Behaviour |
|---|---|
| Native EdgeFlow module missing | Camera shows "needs the full app build"; Discover/Create throw a clear message; Models/Gallery work. |
| Camera permission denied | Camera tab shows copy + Close; Discover/Create still analyse chosen photos. |
| No face in view | Live overlay cleared by the native view; app shows "Show your face to try this effect". |
| No face in photo | Coach returns `no_face` only; Studio disables face effects with explanation. |
| Model load failure | Error copy; handles released; retry by restarting the session. |
| Catalog unreachable | Models tab explains extra packs can't be listed; built-in effects keep working offline. |
| Pack size/SHA-256 mismatch | Install aborts, `.part` deleted, error shown per pack. |
| App backgrounded during live AR | Native view stops on teardown; returning to the tab requires Start again. |
