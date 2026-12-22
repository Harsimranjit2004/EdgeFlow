# EdgeFlow roadmap

Fifteen milestones, four of them (M0–M3) already partially realized in this repository's code, and a
delivery split that decomposes M0 into eleven weeks of features.

## 1. Milestone roadmap (canonical, Technical Blueprint p.30)

### Foundation and core execution

| # | Milestone | Outcome | State |
|---|---|---|---|
| M0 | [Runtime Vertical Slice](milestones/M00-runtime-vertical-slice.md) | One real model loads, executes, and returns results through EdgeFlow | `done` — closed Go with owner scope exception (ADR-0017; Android device rows G13/G15 deferred to M1) |
| M1 | [Model Lifecycle](milestones/M01-model-lifecycle.md) | Manifests, registry, artifacts, install, versioning, rollback | `done` — core + public C ABI (ADR-0018; facade exposure deferred) |
| M2 | [Trust and Integrity](milestones/M02-trust-and-integrity.md) | Signed metadata, hashes, expiry, anti-rollback, secure artifacts | `done` — host/core trust slice (ADR-0019; mobile trust lanes Unverified) |
| M3 | [Runtime Adapter](milestones/M03-runtime-adapter.md) | Runtime abstraction, compatibility, capabilities, error mapping | `done` — host/core slice (ADR-0020; physical mobile execution Unverified) |
| M4 | [Sessions and Leases](milestones/M04-sessions-and-leases.md) | Session lifecycle, pooling, leases, cancellation, quarantine | `done` — host/core slice (ADR-0021; physical mobile execution Unverified) |
| M5 | [Scheduler and Admission](milestones/M05-scheduler-and-admission.md) | Global scheduler, bounded queues, priorities, admission | `done` — host/core slice (ADR-0022; physical mobile execution Unverified) |

### Orchestration and intelligence

| # | Milestone | Outcome | State |
|---|---|---|---|
| M6 | [Model-call DAG](milestones/M06-model-call-dag.md) | Graph registry, typed graph, validation, planning and execution | `done` — host/core slice (ADR-0023; physical mobile execution Unverified) |
| M7 | [Observability](milestones/M07-observability.md) | Traces, metrics, logs, privacy, telemetry export | `done` — host/core slice (ADR-0024; physical mobile telemetry Unverified) |
| M8 | [Contracts and Predictor](milestones/M08-contracts-and-predictor.md) | Typed contracts, validation, predictor registry | `done` — host/core slice (ADR-0025; physical mobile lanes Unverified) |
| M9 | [Reliability + Adaptive](milestones/M09-reliability-and-adaptive.md) | Fallback, circuit breakers, degradation, hysteresis | `done` — host/core slice (ADR-0026; physical device thermal/pressure Unverified) |
| M10 | [Streaming](milestones/M10-streaming.md) | Data rings, timestamps, backpressure, stream lifecycle | `done` — host/core slice (ADR-0027; physical camera/native buffer Unverified) |

### Validation and productization

| # | Milestone | Outcome | State |
|---|---|---|---|
| M11 | [Reference Workload A](milestones/M11-reference-workload-a.md) | Real-time stream-based ML validation | `planned` |
| M12 | [Reference Workload B](milestones/M12-reference-workload-b.md) | Request-based multi-model workflow validation | `planned` |
| M13 | [Additional Runtime Adapters](milestones/M13-additional-runtime-adapters.md) | Core ML, LiteRT and justified runtime integrations | `planned` |
| M14 | [Packaging, CLI and Documentation](milestones/M14-packaging-cli-docs.md) | SDK packaging, native integration, manifest tooling, docs | `done` (host-verified SDK v2 pilot slice, ADR-0028; physical device/expo dev build/registry Unverified; universal mobile NO-GO) |

## 2. Delivery decomposition of M0 (Implementation Plan)

The Implementation Plan is not a second roadmap; it is how the first milestone is shipped. P0 + P1
is 71 features and constitutes the proposed v0.1 scope.

| Delivery milestone | Name | Features |
|---|---|---|
| P0 | Feasibility slice | 14 |
| M1 | Model management and local lifecycle | 17 |
| M2 | Runtime compatibility, contracts and device profiles | 14 |
| M3 | Sessions and resource governor | 10 |
| M4 | Global scheduling and admission control | 5 |
| M5 | Core reliability, developer controls and privacy | 11 |

`P0` is realized here as M0's vertical slice (native runner + fixtures + parity), and `P1-M1…M5` are
delivery slices across the M0–M5 learning roadmap. When a delivery milestone and a roadmap milestone
share a number, they are different objects — always qualify which one is meant.

## 3. Current position

**M0 is complete through W6**, with seven workshops closed and catalogued. [W0 — Runtime
Fundamentals](m0/w0/README.md) (A01–A06) covers the runtime contract, tensor wire format, allocators,
ownership at the seam and process teardown. [W1 — First Inference
Pipeline](m0/w1/README.md) (A01–A08) covers the seeded export, pinned fixtures, native runner,
numerical parity, negative input binding, benchmark method and the sanitizer lane. [W2 — Public C
ABI](m0/w2/README.md) (A01–A12) delivers the versioned C surface. [W3 — Real ExecuTorch
Adapter](m0/w3/README.md) (A01–A09) puts the real ExecuTorch runtime behind `ExecutionInterface` and the
C ABI — `ef_predictor_predict` now executes `models/tinycnn.pte` and matches the reference. [W4 —
Compatibility Resolver](m0/w4/README.md) (A01–A06) compares model requirements against the adapter's
capability report with tri-state evidence (unknown is not support), deterministic ranking and
per-candidate reasons. [W5 — Resource Admission Policy](m0/w5/README.md) (A01–A06) adds the resource
governor: categorized tri-state accounting with shared-weight dedupe, an effective budget with safety
headroom, atomic reservations, admission with reasons, and eviction recommendations that never include
pinned/in-flight resources. [W6 — Reproducible Host CI](m0/w6/README.md) (A01–A05) makes the host build
reproducible: fresh clean Debug/Release/ASan+UBSan/TSan lanes, recorded toolchain/dependency identity,
fail-closed fixture verification, labelled gates with required-inventory checks, and a GitHub Actions
workflow with logs/artifacts. [W7 — Mobile Device
Integration](m0/w7/README.md) (A01–A05) brings the frozen C ABI to mobile through one boundary
contract (ADR-0011: 21 approved `ef_*` functions, closeable handles, copied outputs, worker-only
blocking calls, typed errors) and three thin facades: Android Kotlin/JNI (`bindings/android/`, ADR-0012:
NDK-built arm64-v8a + x86_64 AAR, 16/16 JVM tests, 2/2 emulator instrumentation tests), iOS Swift
(`bindings/ios/`, ADR-0013: static `CEdgeFlow.xcframework` for device/simulator/macOS host, 20/20
`swift test`, simulator slice compile+link), and React Native/Expo TypeScript (`bindings/react-native/`,
ADR-0014: async-only TurboModule-spec contract, 16/16 host tests, dev build required — Expo Go cannot
load custom native modules). A05 reuses the same C01–C16 lifecycle/error/handle contract cases across
Kotlin, Swift and TypeScript (`MobileConformanceContractTest`), records the support matrix and hands
unverified device-gated claims to W8. Physical-device smoke, ExecuTorch on mobile and RN dev builds
remain **unverified** (no hardware/RN toolchain run here). Contracts live in ADRs 0001 (buffers),
0002 (predictor), 0003 (runs), 0004 (ABI versioning), 0005 (ExecuTorch adapter), 0006 (compatibility
data model), 0007 (capability report), 0008 (rules, resolution, conformance), 0009 (resource governor),
0010 (reproducible host CI), 0011 (mobile boundary contract), 0012 (Android integration), 0013 (iOS
integration) and 0014 (React Native facade). [W8 — M0 Integration
Gate](m0/w8/README.md) (A01–A05) evaluates the composed system: evidence freeze (ADR-0015), a C11
public-ABI client running the real TinyCNN through the real ExecuTorch adapter (golden within
`atol=1e-5 rtol=1e-4`, max abs error 2.235e-08; cold load 11.6 ms, cold inference 108.0 ms, warm mean
106.6 ms, backend unknown), 100-cycle handle counters returning to baseline, mobile matrix with
emulator (3/3 × API 37/34) and simulator (10/10 probe) bridge evidence, sanitizer core lane 31/31, and
a go/no-go report recommending **No-Go** for full M0 because physical Android/iOS device rows and
mobile ExecuTorch runtime E2E are Unverified. Contracts now run to ADR-0015.

After M0 closes, [M1 — Model Lifecycle](milestones/M01-model-lifecycle.md): manifests, a registry,
artifacts, installation and rollback, behind the same `model_name` selector that `ef_predictor_create`
already exposes. M0 is not formally closed while the gate recommendation is No-Go pending device
evidence or an owner-approved scope exception.

Verified on 2026-12-21: `ctest` reports 46/46 (the four native parity/lifecycle gates included — native
parity 5/5 pairs, negative binding clean, lifecycle 3/3 in CTest and 50/50 on demand, plus
`MobileAbiInventoryTest`, `MobileConformanceContractTest`, `EdgeFlowM0HostE2eTest` and
`EdgeFlowM0LifecycleCountersTest`), `ctest -R EdgeFlow` reports 36/36, the fresh host matrix lanes
(Debug, Release, ASan+UBSan combined, TSan) each report 40/40 at W6 close, the sanitizer core lane
reports 31/31 for W8, the standalone core build reports 31/31, and `scripts/run_conformance.sh` reports
12/12 per lane including the real-ExecuTorch `EdgeFlowPredictorExecutorchAbiTest`,
`EdgeFlowM0HostE2eTest` and `EdgeFlowFaceMeshE2eTest`. Face mesh example: the real pretrained
MediaPipe Face Mesh (468 landmarks, `scripts/export_facemesh.py`, Apache-2.0 weights) runs through
the public C ABI (`max_abs_error = 1.6e-4`) with a tiny React Native app in
`examples/facemesh-rn-app/` (docs/examples/face-mesh.md) — and on a physical iPhone 18 Pro
(iOS 27.0.1, 2026-12-21) via `EdgeFlowModule.mm` + ExecuTorch 1.5.0 iOS runtime (ADR-0016; G14/G16/G17
Pass; G15 physical Android remains Unverified → still No-Go). Mobile evidence: Kotlin JVM 16/16, Android emulator instrumentation 3/3
(Pixel_7 AVD API 37 arm64-v8a, Pixel_7_2 AVD API 34 arm64-v8a), Swift `swift test` 20/20 (macOS slice) +
simulator runtime probe 10/10 PASS (iPhone 18 Pro, iOS 27.3), iOS simulator slice compile+link,
TypeScript `npm test` 16/16. M0 gate report: `docs/m0/final-report.md`.
| W15 | Public Distribution, Documentation Hosting and Package Discovery | [milestones/W15-public-distribution.md](milestones/W15-public-distribution.md) | release channels, npm/Pages/Release readiness, discovery | `prepared; public distribution BLOCKED` (ADR-0029) |
