# W8 A03 — Mobile End-to-End Matrix

**State:** `done` (bridge evidence Pass; real-model mobile and physical-device rows Unverified)

Verify the approved EdgeFlow path and bindings on Android and iOS, separating
emulator/simulator bridge checks from physical-device runtime evidence.

## Deliverables

- `docs/m0/mobile-matrix.md` — 8 rows (host / Android emulator API 37, API 34 / x86_64 / iOS simulator /
  physical Android / physical iOS / RN dev build) with run commands, log paths, artifact hashes and
  status.
- `docs/evidence/w8/android-emulator-pixel7-api37.log`, `…-api34.log` —
  `connectedDebugAndroidTest` **3/3** each (new `repeatedEngineLifecycleStaysClean`: 25 cycles).
- `docs/evidence/w8/ios-simulator-probe.log` — `Probe.app` on iPhone 18 Pro simulator iOS 27.3:
  **10/10** PASS including `25 repeated lifecycle cycles clean`; `SIMULATOR PROBE OK`.

## Acceptance criteria

- [x] Exact supported combination declared per row (model/runtime/package/OS/architecture or exploratory)
- [x] Native package installs/loads and public lifecycle + bridge tests run on Android emulator (API 37, 34) and iOS simulator
- [x] Output/error/lifecycle identities captured with logs and artifact hashes (AAR `8512f5ba…`, `libedgeflow.so` `7a6a83dd…`, JNI `b499b84d…`, xcframework Info.plist `ff09b41e…`)
- [x] Observed runtime/backend reported only from trustworthy evidence → **unknown** (standalone core)
- [x] Invalid config/model rejection and safe shutdown exercised on emulator and simulator
- [x] Device-specific memory/thermal claims not inferred from emulator/simulator
- [ ] Physical Android device: load, invoke, retrieve typed output, close through application path — **Unverified** (no device attached)
- [ ] Physical iOS device: same — **Unverified** (no device attached, no signing)
- [ ] Real-model E2E on mobile bindings — **Unverified** (mobile packages embed standalone core; ExecuTorch runtime not linked on mobile)
