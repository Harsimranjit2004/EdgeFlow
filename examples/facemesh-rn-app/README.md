# EdgeFlow FaceMesh example app (React Native / Expo)

A deliberately tiny React Native app that runs a **real pretrained face mesh model**
through the `@edgeflow/react-native` facade.

| Item | Value |
|---|---|
| Model | MediaPipe Face Mesh (468 3D landmarks), PyTorch port by Yakhyokhuja Valikhujaev — Apache-2.0 (weights: Google MediaPipe, Apache-2.0) |
| Upstream | https://github.com/yakhyo/mediapipe-face-mesh-onnx (`face_mesh_192x192.pt`, sha256 `58895dac…`) |
| EdgeFlow model | `assets/models/facemesh.pte` (2,470,068 bytes), exported by `scripts/export_facemesh.py` |
| Input | `[1, 3, 192, 192]` float32 RGB in `[0, 1]` (square face crop, 25 % margin) |
| Output | `[1, 1405]` float32 = 468 × (x, y, z) landmarks in 192-crop pixels + face-presence probability |
| Package | this repo's `@edgeflow/react-native` (`file:../../bindings/react-native`) |

## Files

| Path | Role |
|---|---|
| `App.js` | one screen: **Run face mesh** button → engine → predictor → specs → predict → result block |
| `index.js`, `app.json`, `babel.config.js`, `package.json` | minimal Expo entry + config |
| `scripts/prepare-model.sh` | exports `models/facemesh.pte` if missing and copies it to `assets/models/` |
| `assets/models/README.md` | explains the staged `.pte` (generated, gitignored) |

## Run it (development build)

```bash
cd examples/facemesh-rn-app
npm install                      # links @edgeflow/react-native from ../../bindings/react-native
npm run prepare-model            # stages assets/models/facemesh.pte (sha256 printed)
npx expo prebuild                # generates android/ and ios/ native projects
npm run android                  # or: npm run ios
```

**Not implemented in this repository yet (honest status):**

* The native module `"EdgeFlow"` (TurboModule / legacy `NativeModules` bridge) is a
  **proposed** W7-A04 target — `bindings/react-native` ships the typed facade and
  native module contract, not the Kotlin/Swift module glue yet. Until it exists the
  app opens and reports `Native module unavailable` with the facade's actionable
  `loadError`.
* **Expo Go cannot run this app** — custom native modules require a development
  build (`expo prebuild` / `expo run:*`), per `docs/mobile/support-matrix.md`.
* The Android/iOS packages currently embed the standalone core (no ExecuTorch
  runtime), so even with the native module glued in, `createPredictor("facemesh.pte")`
  returns `NOT_FOUND` until the ExecuTorch mobile runtime is linked (see
  `docs/mobile/w7-w8-handoff.md`).

## Host proof of the same model

The model itself is verified end-to-end on host through EdgeFlow's public C ABI:

```bash
.venv/bin/python scripts/export_facemesh.py         # writes models/facemesh.pte + fixtures
ctest --test-dir build -R EdgeFlowFaceMeshE2eTest    # 468 landmarks vs eager reference
```

`EdgeFlowFaceMeshE2eTest` compares all 1405 outputs against the eager PyTorch
reference (`atol=1e-3`, `rtol=1e-3`, observed max abs error `1.6e-4`), checks the
input/output specs, repeated-predict reproducibility and `EF_INVALID_ARGUMENT`
on malformed input. See `docs/examples/face-mesh.md`.
