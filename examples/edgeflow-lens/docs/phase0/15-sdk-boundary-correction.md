# EdgeFlow SDK vs EdgeFlow Lens boundary correction

App/product concerns must not live in `@harsimranjit/edgeflow-sdk`.

## SDK owns (ML/runtime only)
- Native module/runtime loading, frozen C ABI v1 bridge, generic predictor/run/buffer APIs
- Generic frame/stream contract: source/stream IDs, sequence, timestamps, queue bounds, ownership/release, backpressure, metrics
- Model lifecycle/trust/runtime compatibility primitives, manifests (sha256/format/runtime requirements), generic model descriptor loading
- Generic M4/M5/M6/M7/M9/M10 APIs when exported

## App (EdgeFlow Lens) owns
- AR filter visuals (glasses/hat/paint/neon), Mesh overlay rendering, intensity/positioning, filter UX
- FaceMesh crop/preprocessing/landmark interpretation, camera UI/screens, photo/gallery, photo coach, OCR/cutout/studio/video
- Model/effect storefront UI, mock/real catalog client, download/install/uninstall UX, effect-pack manifests; SDK may supply only model verification/trust primitives
- App-side fallbacks/degradation and product copy

## Correction for published 2.2.0
Published 2.2.0 includes a FaceMesh reference camera view and `filterStyle` overlays as a pilot/reference convenience. They are **not** the intended long-term SDK surface. Next SDK release should:
1. remove app-specific filter visuals/filterStyle from the SDK;
2. expose generic native camera/frame + predictor branch APIs instead;
3. move the reference FaceMesh camera/filter renderer into the app or a separate reference/example package.

Until that release, Face Lab uses 2.2.0 as a reference pilot; new product/store/filter/catalog code is added only under `~/Desktop/edgeflow-face-lab` (app), not the SDK.
