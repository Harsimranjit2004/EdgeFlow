# 2. EdgeFlow Repository Capability Audit

Audit target: local checkout `~/Desktop/EdgeFlow-A08` (branch main, M11 package/camera work (`46531e5` line)) and published `@harsimranjit/edgeflow-sdk@2.2.0` (audited before the 2.2.0 filter/view additions; live code and `docs/` here are authoritative).
Documentation claims were cross-checked against headers, source, tests, evidence and the npm tarball.

## Status legend
1 = implemented & verified · 2 = implemented but insufficiently verified · 3 = partially implemented ·
4 = planned/not implemented · 5 = not supported · 6 = requires platform-specific implementation

## Capability matrix

| Area | What actually exists | Status (host / mobile) | Evidence / gap |
|---|---|---|---|
| Public C ABI v1 | 19 public headers: core, predictor, run, buf, model, trust, runtime, session, scheduler, pipeline, telemetry, contract, reliability, stream; additive v1; 151/151 inventory | **1 host**, **2 iOS static lib linked** | `core/include/edgeflow/*.h`, `docs/mobile/abi-inventory.txt`, `tests/conformance`, package runtime archives |
| M0 engine/predictor/run/buffer | Native engine create/destroy, predictor create/warm/predict, run submit/poll/wait/cancel/result/release; JS facade + iOS module wrapper | **1 host**, **1 iOS package path built/device UI linked** (live camera metrics verified in SDK repo FaceMesh example) | `bindings/react-native/src/index.ts`, `native/ios/EdgeFlowModule.mm`, `docs/evidence/m10`, FaceMesh device logs |
| M1 model lifecycle | C ABI in `ef_model.h`; host tests/gate pass | **2/3 mobile** — not exported in JS facade (`capabilityReport` gated); no app download/install/trust UX | requires M1 language binding + native module methods and manifest/digest flow |
| M2 trust & integrity | Ed25519 signed metadata, roots/rotation, freshness/replay/rollback floors, exact SHA-256, hardened uncompressed TAR; host gate PASS | **2 mobile** — not exported; app cannot verify signed registry; bundled FaceMesh explicitly not M1/M2 verified | `core/include/edgeflow/ef_trust.h`, `docs/evidence/m2` |
| M3 runtime resolution/capabilities | Resolver, tri-state capability snapshot, ExecuTorch adapter built; iOS runtime links ExecuTorch 1.5.0 | **2/3 mobile** — JS runtime resolver not exported; app can use M0 predictor but not inspect/enforce capabilities | host gate m3; capability binding gated |
| M4 sessions/leases | Session manager/tokens, pool/lease/concurrency, resource governor estimates, quarantine; host gate PASS | **2** — no JS session API; no mobile device evidence for M4 | `docs/evidence/m4`; resource accounting is estimates not OOM guarantee |
| M5 scheduler/admission | single scheduler, bounded queues, policy v1, deadlines, cancellation, tokens; host gate PASS | **2** — no JS scheduler API; app-owned queue is NOT EdgeFlow M5 | `docs/evidence/m5` |
| M6 pipeline/DAG | compiler/router/executor, node types MODEL/OP/AGGREGATE, bounded in-flight, branches, replay; host gate PASS | **2** — no JS DAG API; FaceMesh camera view bypasses M6 and calls predictor directly | `docs/evidence/m6`; cannot call app-side multi-model sequence “M6 DAG” |
| M7 observability | closed schema v1 telemetry, privacy allowlist, bounded ring, histograms, spans, overhead methodology; host PASS | **2** — no JS telemetry API; package 2.2.0 exposes only native `getLiveStats` for reference view | `core/include/edgeflow/ef_telemetry.h`; Diagnostics uses package `liveMetrics()` only |
| M8 contracts/predictor | contract schema/layers, conversion op, predictor registry/digest resolution; host PASS | **2** — no JS contract/registry API | `docs/evidence/m8` |
| M9 reliability/adaptive | failure taxonomy, retries, breakers, fallback ladder, adaptive proposals; host PASS | **2** — no JS reliability API; no device thermal/pressure signals | `docs/evidence/m9` |
| M10 streaming | packet/clock/GAP/EOS/lifecycle/rings/processor; host fixture PASS | **2** — no JS public stream API; iOS FaceMesh view implements an app/package-local latest-frame queue + metrics directly over M0/AVFoundation | `docs/evidence/m10`; not proof of M10 generic stream API in consumer |
| iOS native binding | Swift Package/facade (`bindings/ios`), native module/view in package 2.2.0, device FaceMesh live camera evidence in SDK repo; app plugin autolinking | **1/2 iOS (pilot)** — FaceMesh reference view and M0 facade; broader API facades incomplete; Release device evidence limited | `bindings/ios`, `examples/facemesh-rn-app`, `docs/evidence/w8`, package `native/ios` |
| Android native binding | Gradle project/AAR build script; host/emulator logs; no package native Android module; no physical device | **2/3 Android**, **2 device missing** | `bindings/android`, `docs/evidence/w8`; G13/G15 Unverified |
| React Native/Expo package | `@harsimranjit/edgeflow-sdk@2.2.0`: M0 TS facade + legacy base64 codec adapter + iOS native module + FaceMesh reference view + Expo config plugin + bundled Apache-2.0 FaceMesh `.pte`; npm public | **1 shipped / 1 iOS pilot** | npm registry 2.2.0; `bindings/react-native`; Face Lab built and launched on iPhone 18 Pro |
| Public live camera/stream API | none generic; reference FaceMesh view is package-provided (mount/props/metrics) | **3** reference only; generic API **4** | capability report M10 gated; package exposes `EdgeFlowCameraView` + `liveMetrics()` |
| M11–M13 workloads/adapters | FaceMesh reference workload exists; multi-model/device workloads not delivered | **4** / partial prototype | `examples/facemesh-rn-app`; no Android device |
| Release/distribution | npm 2.2.0 published; iOS native plugin; Pages/release host pilot; no Android/Maven/CocoaPods/SPM public package | **1/3** | `docs/releases`, npm registry; signing/distribution of native mobile libraries deferred |

## Hard implications for EdgeFlow Lens
1. Use EdgeFlow where real public APIs exist: M0 facade, native runtime, FaceMesh reference camera view.
2. Do not expose M1–M10 as working EdgeFlow capabilities in the app; show required APIs / use
   platform-native implementations clearly labeled where product needs them.
3. Generic camera + multi-model pipeline is package work (next release), not something to fake in JS.
4. Android remains unverified/missing native module; build shared Dart/TS? strategy decision in docs 8.
5. Consumer features requiring OCR/segmentation/cutout can ship Phase 1 with platform-native
   Vision/ML Kit clearly labeled, while EdgeFlow model packs are added as supported.