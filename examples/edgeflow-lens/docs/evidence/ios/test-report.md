# EdgeFlow Lens — iOS build & physical-device test report

- Date: 2026-12-22 (IST)
- App: EdgeFlow Lens `0.1.0`, bundle id `com.harsimranjit.edgeflowlens`
- Location: `examples/edgeflow-lens` (inside the EdgeFlow checkout)
- SDK package: `@harsimranjit/edgeflow-sdk@2.2.0` installed from the npm registry
  (`https://registry.npmjs.org/@harsimranjit/edgeflow-sdk/-/edgeflow-sdk-2.2.0.tgz`,
  integrity `sha512-sCCgOtsyz/whKtcpc/is1WfBx7p6vvktkOqUPIrTM89hmLjLo4QBik3ZDabMNJiZ/6phmGlcfOLwQ9/BKXuTJQ==`)
- Device: physical iPhone 18 Pro (iPhone19,2), UDID `00008160-001C7D2C2EA0000A`, iOS 27.0.1
- Build: signed **Release** with embedded JS bundle (development signing, team `XL2NU27GRY`)
- App bundle: `main.jsbundle` 1,750,629 bytes (sha256 `fa29d6c8…d3b04e4`), bundled
  `facemesh.pte` 2,470,068 bytes (sha256 `01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a`)
- App binary: 20 `_ef_*` C ABI symbols linked (M0 facade path), 590 ExecuTorch symbols
- Camera permission copy (Info.plist): "EdgeFlow Lens uses the front camera on this device for live AR
  effects and face landmarks. Camera frames stay on your device and are never uploaded."

## Checks run

| Check | Command | Result |
|---|---|---|
| TypeScript | `npm run typecheck` | **PASS** — 0 errors |
| Unit + boundary tests | `npm test` | **PASS** — 19/19 (7 SDK-boundary/architecture + 12 Photo Coach math) |
| iOS prebuild | `CI=1 npx expo prebuild --platform ios --clean --no-install` | **PASS** — plugin copied native module/view/model, `EdgeFlowLens.xcodeproj` links runtime archives |
| CocoaPods | `pod install` | **PASS** |
| iOS Release device build | `xcodebuild -workspace EdgeFlowLens.xcworkspace -scheme EdgeFlowLens -configuration Release -destination 'generic/platform=iOS' -derivedDataPath build/ReleaseSigned DEVELOPMENT_TEAM=XL2NU27GRY CODE_SIGN_STYLE=Automatic build` | **PASS** — `BUILD SUCCEEDED`, 0 errors |
| Physical install + launch | `xcrun devicectl device install app` + `process launch --activate` | **PASS** — default launch opens the Camera tab |

## Physical-device flows

| # | Flow | Status | Evidence |
|---|---|---|---|
| 1 | Camera tab opens first; Start camera mounts the package camera view and requests permission on device | **Pass** | `device-final-launch.jpg`, `device-launch-camera.jpg` |
| 2 | Live Face Mesh + **None** effect: preview + LIVE indicator + effect carousel + Pause/Landmarks/Stop controls above the tab bar | **Pass** | `device-launch-camera.jpg` |
| 3 | Live **Paint** effect on the face | **Pass** | `device-interaction-1.jpg` |
| 4 | Live **Glasses** effect tracking the eyes | **Pass** | `device-interaction-2.jpg` |
| 5 | Live **Neon** outline effect | **Pass** | `device-live-neon.jpg` |
| 6 | Discover tab renders Photo Coach intro | **Pass** | `device-tab-discover.jpg` |
| 7 | Still-photo analysis through the **public M0 facade** on device: bundled synthetic sample photo → 468 landmark dots drawn over the image → suggestion "Good framing — face centered, lighting even, image sharp." | **Pass** | `device-photo-coach.jpg` |
| 8 | Create tab: sample photo analysed, **Glasses** overlay placed on the eyes, effect/strength pills and Save/Share buttons | **Pass** | `device-studio.jpg` |
| 9 | Studio save: `react-native-view-shot` capture + gallery store wrote `creation-1797943933503.png` (304,774 bytes) inside the app container; file copied off device and inspected — real composite of photo + glasses | **Pass** | `device-creation-sample.png` |
| 10 | Gallery lists saved creations with **Edited** badge, timestamps, Share/Delete, item count 2 and 0.4 MB on device | **Pass** | `device-tab-gallery.jpg` |
| 11 | Models tab: included Face Mesh card, storage 2.4 MB (bundled model staged into Documents/models), catalog-unreachable copy, verification explanation | **Pass** | `device-tab-models.jpg` |
| 12 | Settings: on-device inference check through the public M0 facade — `OK · input [1,3,192,192] → output [1,1405] · 1405 floats · warm 66 ms · predict 69 ms` (run on device) | **Pass** | `device-settings.jpg` |
| 13 | Settings: SDK identity, capability report, live metrics, licenses | **Pass** (rendered on device; metrics section populated from `liveMetrics()` after live sessions) | `device-settings.jpg` |
| 14 | App relaunch clean and no crash across the captured session | **Pass** | screenshots above |

Screens 7 and 8 used the bundled synthetic sample photo (MIT, `assets/sample-face.png`) because
the capture was automated through exact builds with `EXPO_PUBLIC_LENS_EVIDENCE_PHOTO=1` /
`EXPO_PUBLIC_LENS_EVIDENCE_CREATE=1`; the save in row 9 used `EXPO_PUBLIC_LENS_EVIDENCE_SAVE=1`.
Those flags only preselect a photo/tab in those exact builds — the inference, overlay and file-save
code paths are the same ones the picker flow calls. Evidence screenshots 1–5 show the tester's own
camera preview (same convention as `docs/evidence/m11` in the EdgeFlow repo). No photo content
appears in diagnostics.

## Not yet verified on a physical device (honest status)

| Area | Status | Why / next |
|---|---|---|
| Photo picker & system-camera capture paths (`expo-image-picker` → `pickPhoto.ts`) | **Unverified** | Requires tapping Choose photo / Take photo (and the iOS picker sheet). Same `analyzePhoto()` call as row 7. |
| Share sheet (`expo-sharing`) | **Unverified** | Requires tapping Share PNG / Share. |
| Delete from Gallery | **Unverified** | Requires tapping Delete. |
| Pause / Landmarks / Stop button taps, error states (permission denied, camera unavailable) | **Unverified** in this app build | Controls render; toggling not captured. The same native view's pause/resume/no-face/stale/no-face-clear behaviour is covered by EdgeFlow repo evidence `docs/evidence/m11/step2-live-queue.md` (63.5 s soak, ~20 fps, infer p50 43.5 ms, 0 stale, 0 predict errors). |
| Models catalog download → verify → install → uninstall on device | **Unverified** | Needs a reachable dev catalog (`EXPO_PUBLIC_CATALOG_URL=<mac-lan-ip>:8787`) and taps; catalog-unreachable state verified (row 11). |
| Background/foreground, incoming call, 1–5 min soak in this app build | **Unverified** | Not run in this session; native view teardown/lifecycle inferred from SDK repo M11 evidence, not re-measured here. |
| Android | **Not supported** | No Android native module in SDK 2.2.0; no physical Android device attached. |

## Bugs found and fixed during device verification

1. Camera controls were hidden behind the bottom tab bar in the first build — the bottom panel now
   extends behind the tab bar (controls padded above it) and its opaque background also covers the
   native view's HUD strip (`src/screens/CameraScreen.tsx`).
2. The SDK Expo plugin set the camera permission copy to the old "EdgeFlow Face Lab" text — added
   an app-owned config plugin (`plugins/withLensCameraCopy.js`) ordered before the SDK plugin so its
   Info.plist copy wins.
3. Models tab showed "…" for storage when the catalog was unreachable — local storage is now read
   before the catalog fetch.

## Evidence files

- `device-final-launch.jpg` — default production build launch (Camera, live None)
- `device-launch-camera.jpg` — live camera, None effect, controls + carousel
- `device-interaction-1.jpg` — live Paint, `device-interaction-2.jpg` — live Glasses, `device-live-neon.jpg` — live Neon
- `device-tab-discover.jpg` — Discover intro, `device-photo-coach.jpg` — analysed sample + landmarks + tip
- `device-studio.jpg` — Studio with Glasses overlay, `device-creation-sample.png` — saved composite PNG
- `device-tab-gallery.jpg` — gallery with 2 edited creations
- `device-tab-models.jpg` — Models tab (included Face Mesh, 2.4 MB storage, catalog copy)
- `device-settings.jpg` — Settings + on-device inference check result
- `build-summary.txt` — exact commands and outcomes