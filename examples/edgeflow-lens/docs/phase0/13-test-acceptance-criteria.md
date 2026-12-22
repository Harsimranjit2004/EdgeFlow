# 13. Test & Acceptance Criteria

## Functional acceptance (per feature)
Each feature requires: real EdgeFlow or clearly labeled platform-native dependency; input/output
contract documented; ownership/lifecycle; error behaviour; smallest end-to-end workflow tested on
device; cleanup verified; failure paths tested; diff reviewed.

## Automated checks
- TypeScript typecheck/tests; package boundary/integrity tests; manifest parser + download state-machine
  unit tests (hash mismatch, size mismatch, interrupted resume, unsupported format, disk full);
- Native build succeeds Debug + Release; no `_ef_*` duplication/private symbols outside package;
- C ABI package tests (EdgeFlow repo host 20/20; host core suite when relevant);
- No raw frames/landmarks in logs/telemetry (grep + runtime privacy test).

## Physical-device iOS matrix (iPhone 18 Pro, iOS 27.x, Release + embedded JS bundle)
| Case | Pass criteria |
|---|---|
| Fresh install / cold start | camera tab opens; no crash; permission requested only after Start |
| Permission grant | preview + FaceMesh overlay/Filters live; active indicator visible |
| Permission deny / Settings revoke | clear copy; no crash; non-camera tabs work; retry after Settings |
| No face / face leaves / multiple faces (if supported) | no-face clears stale overlay immediately; no frozen mesh; multi-face behavior documented |
| Pause / resume | preview live; inference stops; counters freeze; resume continues without stale burst |
| Stop / restart / navigate away | capture stops; pending frames/predictor/engine released exactly once; restart clean |
| Background / foreground / incoming call / lock | stream stops, overlay clears, indicators accurate, clean resume |
| Front/rear switch | preview/overlay coordinate mapping correct; no mirrored mismatch |
| Effects/intensity/position/mesh toggle | renderer updates; reset works; no memory growth |
| Model pack download/verify/install/update/uninstall/recover | digest mismatch rejected; interrupted download resumes/retries; offline installed pack loads; storage counts accurate |
| Missing/incompatible/corrupt model | error copy; fallback to bundled FaceMesh or feature disabled; no crash |
| Sample M0 run (TinyCNN/FaceMesh) | createPredictor/warm/predict succeed through public package; metrics recorded separately from live camera |
| 1-minute and 5-minute live soak | camera/infer/render FPS, p50/p95/p99, drops by reason, stale, queue high-water, predict errors, memory, thermal recorded; no unbounded memory growth; ≥ targets or documented limit |
| Photo capture / gallery / delete / export | local file correct orientation; delete removes data; export user-initiated |
| Accessibility | VoiceOver labels/states/targets; reduced motion; contrast check |

## Later phases
- Platform-native OCR/QR accuracy sample set; segmentation quality/blur stability; detector broad-category
  accuracy; embedding license/quality; video recording with timestamps/frame order/cancellation/memory;
  Android full matrix on named physical device. Do not mark complete without device evidence.
