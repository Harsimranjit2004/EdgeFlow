# Photo Coach — measurable definitions

The Photo Coach (`Discover` tab) never shows an invented "quality score". Every suggestion is
derived from a computed value and appears only when that value crosses a fixed threshold.
All functions live in `src/edgeflow/photoMath.js` and are covered by
`tests/photo-math.test.mjs`.

## Pipeline

1. User picks/takes one still photo (system photo picker or system camera UI — platform-native,
   no EdgeFlow involvement). The photo stays on the device.
2. `expo-image-manipulator` crops the centred square and resizes it to 192×192.
3. `jpeg-js` decodes the 192×192 JPEG to RGBA in JS (`useTArray: true`, no `Buffer` needed).
4. `toModelTensor` packs `[1,3,192,192]` float32 RGB in `[0,1]` (channels-first) — the exact
   contract of the bundled Face Mesh model.
5. `@harsimranjit/edgeflow-sdk` M0 facade runs the model on-device:
   `createEngine({maxSessions:1, storageRoot:"models"})` → `createPredictor("facemesh.pte")` →
   `warm()` → `predict(tensor)` → close predictor and engine in `finally`.
6. `decodeModelOutput` splits the 1405 floats into 468 landmarks (x, y, z in 192-crop pixels)
   and a presence score. `mapLandmarksToPhoto` maps them to photo-normalised coordinates
   (`0..1` of the full photo, accounting for the centred square crop).
7. `measureFace`, `measureImageStats` and `coach` produce the measurements and tips below.

## Measurements

| Value | Definition |
|---|---|
| `presence` | Model output element 1404 (face-presence logit/sigmoid; ≥ 0.5 means face present) |
| `face.widthFraction` | Face landmark bounding-box width ÷ photo width |
| `face.dx`, `face.dy` | Bounding-box centre minus target centre `(0.50, 0.45)` of the photo |
| `face.rollDeg` | Angle of the line between outer eye corners (landmarks 33 → 362) in degrees |
| `face.clipped` | Bounding box within 2% of any photo edge |
| `image.meanLuma` | Mean Rec.601 luma (0–255) over the 192×192 analysis crop |
| `image.clippedDarkFraction` | Fraction of crop pixels with luma < 12 |
| `image.clippedBrightFraction` | Fraction of crop pixels with luma > 243 |
| `image.laplacianVariance` | Variance of the 4-neighbour Laplacian of luma over the crop |

## Thresholds (`COACH` in `photoMath.js`)

| Tip id | Fires when | Text |
|---|---|---|
| `no_face` | `presence < 0.5` | Point the camera at a face so the coach can measure framing and lighting. |
| `move_closer` | `widthFraction < 0.18` | Move closer — the face is small in the frame. |
| `step_back` | `widthFraction > 0.78` | Step back a little — the face fills most of the frame. |
| `center_subject` | `|dx| > 0.12` or `|dy| > 0.14` | Center the subject — move the camera {left/right/up/down} a bit. |
| `whole_face` | `clipped` | Keep the whole face in frame. |
| `level` | `|rollDeg| > 12°` | Level the camera — the face is tilted. |
| `lighting_dark` | `meanLuma < 60` or `clippedDarkFraction > 0.25` | Improve lighting — the photo is dark. |
| `lighting_bright` | `meanLuma > 215` or `clippedBrightFraction > 0.25` | Soften the light — bright areas are blown out. |
| `hold_still` | `laplacianVariance < 35` | Hold still — the photo looks soft. |
| `good_framing` | no other tip fired | Good framing — face centered, lighting even, image sharp. |

The UI shows the measured values behind the tips under **Show measurements**.

## Known limits

- Only one face is analysed: the model runs on a single centred square crop. Group-photo
  detection ("group photo detected") is **not** implemented and is not claimed.
- Lightroom-style blur estimation is approximated by Laplacian variance on the 192×192 crop;
  resizing itself softens detail, so the threshold is deliberately low (35) and is tunable with
  the unit tests as the source of truth.
- Motion-blur direction, eye state/blink and "camera stability" are not measured.
- The Face Mesh model is the bundled package reference artifact — not M1/M2 registry-verified.
