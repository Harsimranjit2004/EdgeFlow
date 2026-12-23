# EdgeFlow Lens

A private, offline-first AI camera app powered by the published EdgeFlow mobile SDK
(`@harsimranjit/edgeflow-sdk@2.5.0`). One consumer experience — live AR face filters, a measured
Photo Coach, a Face Effects Studio, a local gallery and an effects/models store — built around
what the real public SDK can execute on a physical iPhone today.

> **Status: iOS development build, host + physical-device verified for the flows below.
> Android has no native module yet and is not supported. M1–M10 language bindings are gated in
> the SDK.** Details and evidence: `docs/evidence/ios/test-report.md`.

## What works on device

| Tab | What you can do | Runs on |
|---|---|---|
| **Camera** | Start the front camera, pick an effect (None, Glasses, Hat, Face Paint, Neon), pause/resume, stop, toggle landmark points. No-face shows a hint and clears the overlay. | EdgeFlow package reference camera view → bundled Face Mesh model (`facemesh.pte`) on ExecuTorch 1.5.0. Front camera only. |
| **Discover** | Choose/take a photo and get Photo Coach tips (move closer, step back, center, keep face in frame, level, lighting, hold still, good framing) with the measurements behind them. | EdgeFlow M0 public facade (`createEngine → createPredictor → warm → predict`) on a 192×192 crop of the photo; thresholds in `src/edgeflow/photoMath.js`, documented in `docs/photo-coach.md`. |
| **Create** | Pick a photo, apply Glasses/Hat/Face Paint/Neon with Soft/Medium/Full strength, compare original, save a PNG to the local gallery, or share it. | Same EdgeFlow Face Mesh landmarks; effects drawn with React Native views; PNG export via `react-native-view-shot`. |
| **Gallery** | Your photos and creations in app-private storage: add from library, take a photo, share, delete; shows item count and storage used. | App-private `Documents/lens/gallery/` + `expo-file-system`; `expo-sharing`. No cloud sync. |
| **Models** | See included Face Mesh effects; **Run on-device verification** — EdgeFlow M1 registry/import/activate/lease/cache, M2 signed-manifest verification (pinned dev root, Ed25519) + artifact integrity, M3 runtime probe and pinned resolution; browse a catalog of extra packs, download + verify (byte size and SHA-256) + install + remove; storage used. | EdgeFlow `EdgeFlowModel` module (M1/M2/M3); app pack store (`expo-crypto`, `expo-file-system`); EdgeFlow M0 predictor loads verified `.pte` files. Extra packs show "coming soon" until converted. |
| **Settings ⚙** | Privacy summary, on-device inference check (M0 smoke run), SDK/package identity, model contract + digest, capability report, live metrics (FPS, p50/p95/p99, drops, stale, queue, errors, memory), licenses. | Public SDK exports + `edgeflow.liveMetrics()`. |

## What is not implemented (and why)

- **Rear camera, snapshot from the live preview, multi-face, live effect intensity/position** — the
  2.2.0 package camera view is front-camera only and exposes no snapshot or per-face output to JS.
  The Studio's effect strength works because that path is app-rendered.
- **Hand / gesture / pose effects, person segmentation, background blur/replace, object
  detection, scene classification, OCR, QR, cutouts/stickers (including mobile subject lifting),
  embeddings, video recording, pet/travel lenses** — these need either a generic native
  camera→predictor-branch API in the SDK, exported `.pte` models, or platform-native (Vision /
  ML Kit) adapters. They are not faked here; see `docs/edgeflow-feature-matrix.md` and
  `docs/phase0/` for the plan and model/licensing research.
- **Android** — the SDK package ships no Android native module and no physical Android device is
  attached.
- **Signed model trust** — M1/M2 bindings are gated; pack verification is app-level (size +
  SHA-256) and labelled as such in the UI.

## SDK boundary

The app imports EdgeFlow only from the installed npm package (`src/edgeflow/sdk.ts`) and calls
only exported members: `createEdgeFlow`, `SDK_VERSION`, `SURFACE_VERSION`, `ABI_VERSION`,
`CAPABILITY_REPORT`, `EdgeFlowStatus`, `RunState`, `statusNameFor`, `BUNDLED_FACEMESH_MODEL`,
`LIVE_REFERENCE_CAMERA_COMPONENT`, `createEngine`, `createPredictor`, `inputSpec`, `outputSpec`,
`warm`, `predict`, `close`, `liveMetrics`. It never copies EdgeFlow source or headers, never
calls `ef_*`, and never reaches into `NativeModules` (`tests/package-boundary.test.mjs` enforces
this). Platform-native steps (photo picker, system camera UI, crop/resize, PNG export, sharing)
are separate adapters and are labelled as such in the UI and docs.

**Package identity**

| Field | Value |
|---|---|
| Package | `@harsimranjit/edgeflow-sdk` |
| Version | `2.2.0` (npm dist-tag `latest`) |
| Tarball | `https://registry.npmjs.org/@harsimranjit/edgeflow-sdk/-/edgeflow-sdk-2.2.0.tgz` |
| Integrity | `sha512-sCCgOtsyz/whKtcpc/is1WfBx7p6vvktkOqUPIrTM89hmLjLo4QBik3ZDabMNJiZ/6phmGlcfOLwQ9/BKXuTJQ==` |
| License | MIT (bundled Face Mesh model Apache-2.0) |
| Peer | `react-native >=0.76` (optional) |

## Run it

Requirements: Node 20+, Xcode with an iOS development team, CocoaPods, a physical iPhone
(Expo Go cannot load the EdgeFlow native module). From `examples/edgeflow-lens`:

```bash
npm install
npm run typecheck
npm test

CI=1 npx expo prebuild --platform ios --clean --no-install
cd ios && pod install
xcodebuild -workspace EdgeFlowLens.xcworkspace -scheme EdgeFlowLens \
  -configuration Release -destination 'generic/platform=iOS' \
  -allowProvisioningUpdates -derivedDataPath build/ReleaseSigned \
  DEVELOPMENT_TEAM=<YOUR_TEAM_ID> CODE_SIGN_STYLE=Automatic build
xcrun devicectl device install app --device <UDID> \
  build/ReleaseSigned/Build/Products/Release-iphoneos/EdgeFlowLens.app
xcrun devicectl device process launch --activate --device <UDID> com.harsimranjit.edgeflowlens
```

The optional catalog for the Models tab is a local development service (no inference):

```bash
node mock-backend/server.mjs            # http://127.0.0.1:8787
EXPO_PUBLIC_CATALOG_URL=http://<mac-lan-ip>:8787 npx expo prebuild --platform ios --clean
```

Without it the Models tab explains that extra packs can't be listed and built-in effects keep
working offline.

## Tests and evidence

| Check | Command | Result |
|---|---|---|
| TypeScript | `npm run typecheck` | PASS (0 errors) |
| Unit + boundary tests | `npm test` | 19/19 PASS (7 boundary/SDK-surface + 12 Photo Coach math) |
| iOS Release device build | `xcodebuild` (above) | PASS — signed, `BUILD SUCCEEDED`, embedded `main.jsbundle`, `facemesh.pte` in bundle, `_ef_*` symbols linked in the app binary |
| Physical iPhone 18 Pro launch + live AR | `devicectl install/launch` + screenshot | See `docs/evidence/ios/test-report.md` |

Evidence files live in `docs/evidence/ios/` (no photos, faces or landmarks in evidence — only
numeric/UI screenshots).

## Docs

- `docs/architecture.md` — layers, live-AR and still-photo pipelines, storage, failure matrix
- `docs/photo-coach.md` — measurable definitions and thresholds
- `docs/edgeflow-feature-matrix.md` — M0–M10 status in this app + deferred features
- `docs/phase0/` — the 14 Phase 0 research/design deliverables + SDK boundary correction
- `docs/evidence/ios/test-report.md` — device/build evidence and unverified items

## Privacy

No account, no cloud inference, no analytics, no face identification or emotion labels. Camera
frames stay in the package's native view; chosen photos and saved creations stay in app-private
storage until you share or delete them. Diagnostics hold counters and version strings only.
Photos are analysed only when you pick one; deleting a gallery item removes its file.

## License

MIT — see `LICENSE`. Bundled Face Mesh architecture/weights are Apache-2.0.
