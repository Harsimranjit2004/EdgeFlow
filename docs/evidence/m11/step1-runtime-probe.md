# M11 Step 1 — iOS runtime probe on physical iPhone 18 Pro

- Date: 2026-12-22T07:37:33Z
- Device: Harsimranjit’s iPhone              00008160-001C7D2C2EA0000A (UDID)              connected     iPhone 18 Pro (iPhone19,2)   physical 
- App bundle: com.harsimranjit.edgeflowfacemesh (installed debug build)
- Screenshot: docs/evidence/m11/ios-device-step1-runtime-probe.png
- Bundled model: facemesh.pte sha256 01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a
- Sample image: examples/facemesh-rn-app/sample-face.png (deterministic synthetic illustration generated for this probe; MIT) sha256 cde9ec77dda6213a2695cd901817c14942cff513201925f36e3d15dfcc7b2762
- Runtime app dylib: examples/facemesh-rn-app/ios/build/DerivedData/Build/Products/Debug-iphoneos/EdgeFlowFaceMesh.app/EdgeFlowFaceMesh.debug.dylib (18M)
- EdgeFlow C ABI exports linked in app dylib: 21 symbols
- Key C ABI symbols present:
  - _ef_engine_create
  - _ef_predictor_create
  - _ef_predictor_input_spec
  - _ef_predictor_output_spec
  - _ef_predictor_warm
  - _ef_predictor_predict
  - _ef_version
- ExecuTorch symbols linked in app dylib: 724 matching symbols

## Device probe console output (Metro log)
```
 LOG  EDGEFLOW_RUNTIME_PROBE {"createPredictor":"ok","inputShape":"[1,3,192,192] f32","outputFloats":1405,"landmarks":468,"presence":0.9999730587005615,"landmark1":{"x":96.61971282958984,"y":107.5706787109375,"z":-19.120861053466797},"inferenceMs":101,"image":"synthetic sample-face.png","faceDetected":false}
```

Interpretation: predicate createPredictor succeeded through the public TypeScript facade -> native module -> EdgeFlow C ABI -> ExecuTorch adapter on the physical device; warm-up succeeded; bundled sample input produced 1405 output floats (468 landmarks + presence) in 101 ms; presence 0.999973. Vision face detection did not crop the synthetic illustration (faceDetected=false), so preprocessing used the center crop; the live camera panel on the same screen independently shows real face mesh at 1.000 with a 201 px Vision crop.
