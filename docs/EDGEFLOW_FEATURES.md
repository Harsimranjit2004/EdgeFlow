# EdgeFlow — Feature Inventory

Everything EdgeFlow currently provides across the C ABI core, the language SDKs, the apps, and
the tooling. Generated from the repository state at `main` (post-M14 / W15, SDK 2.5.1 in source,
Lens 3D lens in progress).

> Status vocabulary: **Verified** = host tests + gate + device evidence where applicable ·
> **Host + device (Android raw C ABI)** = ran on vivo V2420 · **Gated** = C ABI shipped and
> host-gated, language binding not exposed yet · **Unverified** = not tested on that platform ·
> **Out of scope / not supported** = deliberately absent.

---

## 1. What EdgeFlow is

- On-device ML orchestration SDK: runs model inference locally on mobile devices, with a
  versioned **C ABI v1 (frozen, 151 exported `ef_*` functions, additive-only growth)**, C11/C++17
  clean public headers, no exceptions across the ABI, opaque token handles, borrowed input /
  owned output buffers.
- Managed runtime: model registry/trust/activation, capability probing and model resolution,
  sessions and leases, admission control and scheduling, model-call DAGs, telemetry,
  typed contracts and predictor resolution, reliability/retry/fallback/adaptive control, and
  stream processing — all under one handle-based C API.
- Ships with: React Native / Expo SDK (`@harsimranjit/edgeflow-sdk`), platform facades
  (iOS ObjC++ native modules, Android JNI/Kotlin modules), CLI, developer website, example apps,
  and the consumer **EdgeFlow Lens** camera app.

---

## 2. C ABI surface — 151 functions in 19 public headers

Public headers live in `core/include/edgeflow/`. Every `extern "C" EF_API` goes through
`edgeflow::error::boundary`; a caller handle is a map key, never dereferenced.

### 2.1 Core runtime — M0 (21 functions)

| Header | Functions |
|---|---|
| `ef_core.h` (4) | `ef_abi_version`, `ef_version`, `ef_engine_create`, `ef_engine_destroy` |
| `ef_predictor.h` (6) | `ef_predictor_create`, `ef_predictor_destroy`, `ef_predictor_warm`, `ef_predictor_predict`, `ef_predictor_input_spec`, `ef_predictor_output_spec` |
| `ef_run.h` (6) | `ef_predictor_submit`, `ef_run_poll`, `ef_run_wait`, `ef_run_cancel`, `ef_run_result`, `ef_run_release` |
| `ef_buf.h` (3) | `ef_buf_create`, `ef_buf_data`, `ef_buf_release` |
| `ef_status.h` (2) | `ef_status_string`, `ef_last_error_message` |

Features: engine lifecycle (max sessions, storage root), synchronous `predict` and asynchronous
`submit`/`poll`/`wait`/`cancel`/`result`/`release` runs, warm-up, tensor spec discovery,
owned-output buffers, status codes 0–19 (`EF_BUSY = 19` additive).

### 2.2 Model life-cycle — M1 (26 functions, `ef_model.h`)

`ef_model_registry_create`, `ef_model_registry_destroy`, `ef_model_registry_reconcile`,
`ef_model_register`, `ef_model_import_file`, `ef_model_lookup`, `ef_model_list`,
`ef_model_remove`, `ef_model_activate`, `ef_model_rollback`, `ef_model_acquire_lease`,
`ef_model_lease_release`, `ef_model_cache_stats`, `ef_model_cache_set_quota`,
`ef_model_cache_evict`, `ef_model_manifest_digest`, `ef_model_check_compatible`,
`ef_model_discover_compatible`, `ef_model_catalog_discover`, `ef_model_transfer_begin`,
`ef_model_transfer_progress`, `ef_model_transfer_complete`, `ef_model_transfer_fail`,
`ef_model_transfer_cancel`, `ef_model_transfer_status`, `ef_model_transfer_release`.

Features: durable registry with reconcile report and corrupt-state detection, model versions and
variants, activation generations, rollback, model leases, cache quota/eviction/stats,
compatibility checks against capability snapshots, manifest digest, 7-step delegated transfer
state machine (transfer callbacks are host-only and not bound in the RN SDK), catalog discovery.
Multi-artifact install is **not supported**.

### 2.3 Trust & integrity — M2 (10 functions, `ef_trust.h`)

`ef_trust_store_create`, `ef_trust_store_destroy`, `ef_trust_store_get_state`,
`ef_trust_store_reset_state`, `ef_trust_store_update_roots`, `ef_trust_verify_ed25519`,
`ef_trust_verify_manifest`, `ef_trust_signed_payload`, `ef_integrity_verify_file`,
`ef_model_import_signed`.

Features: Ed25519 signed metadata over a canonical payload; app-pinned trust roots, minimum
signature threshold and root rotation; durable freshness / replay / rollback-epoch / clock-skew
floors with fail-closed corrupt state and explicit recovery; streaming exact-size + SHA-256 file
integrity; hardened **uncompressed** ustar TAR bundle extraction; signed model import
(`ef_model_import_signed`); statuses `EF_UNTRUSTED`, `EF_ARCHIVE_REJECTED`. Compressed archives
and TUF/PKI are **out of scope**.

### 2.4 Runtime adapter & capabilities — M3 (6 functions, `ef_runtime.h`)

`ef_runtime_probe_capabilities`, `ef_runtime_capabilities_finalize`,
`ef_runtime_capabilities_is_stale`, `ef_runtime_capabilities_serialize`,
`ef_runtime_resolve_model`, `ef_runtime_predictor_create`.

Features: provenance-bearing tri-state capability snapshot (known/unknown/unsupported) with
canonical snapshot key, staleness detection and serialization; internal adapter lifecycle seam
with fake contract tests; ExecuTorch adapter (pinned runtime, model/runtime resolver requiring an
M2 trust verdict for the exact manifest digest, `ef_runtime_predictor_create` loads the pinned
artifact behind the M0 predictor path). Operator inventory is reported as unknown
(probe-needed); observed backend is unknown; host arm64 only for device-verified lanes so far.

### 2.5 Sessions & leases — M4 (16 functions, `ef_session.h`)

`ef_session_manager_create`, `ef_session_manager_destroy`, `ef_session_manager_get_stats`,
`ef_session_manager_apply_memory_pressure`, `ef_session_manager_shutdown`, `ef_session_open`,
`ef_session_close`, `ef_session_release`, `ef_session_get_info`, `ef_session_input_spec`,
`ef_session_output_spec`, `ef_session_execute`, `ef_session_lease_acquire`,
`ef_session_lease_execute`, `ef_session_lease_release`, `ef_session_quarantine`.

Features: keyed session state machine with single-flight load; opaque lease tokens with balanced
acquire/release and exact version pin; bounded pool / lease / global execution concurrency with
serialized adapter calls; EdgeFlow resource governor reservations and budgets with advisory
memory pressure and idle-only eviction; two-lease drain/close; explicit and automatic quarantine
with close-and-reopen recovery. Accounting is estimates (not OS/GPU memory guarantees).

### 2.6 Scheduler & admission — M5 (9 functions, `ef_scheduler.h`)

`ef_scheduler_create`, `ef_scheduler_destroy`, `ef_scheduler_submit`, `ef_scheduler_cancel`,
`ef_scheduler_task_status`, `ef_scheduler_task_wait`, `ef_scheduler_task_take_output`,
`ef_scheduler_task_release`, `ef_scheduler_get_stats`.

Features: single global scheduler, bounded per-class queues, fixed worker set; deterministic
policy v1 (class bands, priority, capped within-class aging, FIFO); strict vs best-effort unknown
estimates; deadline feasibility and queued expiry; M4 resource reservation before dispatch with
`EF_QUOTA` oversize/budget reasons and safe victim hints; queued/running/cooperative cancellation
with completion-wins semantics; deterministic replay trace and negative controls. Native in-flight
cancel is **not supported**.

### 2.7 Model-call DAG — M6 (4 functions, `ef_pipeline.h`)

`ef_pipeline_compile`, `ef_pipeline_plan_digest`, `ef_pipeline_plan_destroy`, `ef_pipeline_run`.

Features: bounded schema v1 with `MODEL` pinned nodes, allowlisted `OP` identity and
scale-bias, `AGGREGATE` sum; static validation with cycle witness; exact model/trust/compat/stale
fact gates; deterministic immutable plan digest; synchronous caller-thread coordinator submitting
every node to the single M5 scheduler seam (no graph threads/worker pools), bounded in-flight,
deadline/cancellation (pending/in-flight cancel unsupported), stale/duplicate callback
suppression; refcounted typed buffer routing / fan-out / fan-in and bounded live intermediates;
INT32 0/1 conditional branches, skip/merge, fail-fast / allow-independent / tolerate policies;
no retries; 500 fuzzed invalid rejects; replay trace hash; negative controls
(cycle_bypass, early_release, second_scheduler). Real TinyCNN model node through M5/M4 with
host parity 1.19e-7.

### 2.8 Observability — M7 (9 functions, `ef_telemetry.h`)

`ef_telemetry_configure`, `ef_telemetry_destroy`, `ef_telemetry_emit`,
`ef_telemetry_validate_event`, `ef_telemetry_snapshot`, `ef_telemetry_report`,
`ef_telemetry_inspect`, `ef_telemetry_inspect_run`, `ef_telemetry_export_pull`.

Features: closed schema v1 with 16 fixed event codes; privacy allowlist validator rejecting
payloads/paths/user identifiers/free-form strings; disabled-by-default early-return hooks;
bounded ring 16..1024 overwrite-oldest with overflow/sampling/invalid counters; pull-based
off-by-default export with batch/rate/buffer bounds and per-record privacy revalidation; separate
queue/cold-warm/load/pipeline histograms with sample/drop/overflow counts, ≥20-sample p50/p95
upper bounds and measured/estimated/unknown provenance; correlated M6 run/node → M5
admission/task → M4 session spans; read-only snapshot/report/inspect/run-inspection with
incomplete/partial markers; paired host overhead methodology; no callbacks/network/UI.

### 2.9 Contracts & predictor — M8 (20 functions, `ef_contract.h`)

`ef_contract_serialize`, `ef_contract_deserialize`, `ef_contract_digest`,
`ef_contract_validate`, `ef_contract_validate_runtime`, `ef_contract_validate_values`,
`ef_contract_validate_outputs`, `ef_operation_list`, `ef_operation_describe`,
`ef_operation_execute`, `ef_predictor_registry_create`, `ef_predictor_registry_destroy`,
`ef_predictor_registry_register_provider`, `ef_predictor_registry_register_spec`,
`ef_predictor_registry_lookup`, `ef_predictor_registry_list`, `ef_predictor_resolve`,
`ef_predictor_create_from_resolution`, `ef_predictor_spec_serialize`,
`ef_predictor_spec_deserialize`.

Features: closed explicit contract schema v1 with canonical text round-trip and digest, no
semantic guessing; four ordered validation layers (structure, static types, runtime capability,
instance values/outputs) with stable privacy-safe errors; allowlisted
`layout_nhwc_to_nchw_normalize` v1 conversion with declared 1 copy / 1 allocation / bounded
resource and downstream revalidation; immutable named predictor registry and input-provider
metadata; exact dependency resolution pinning model/version/digest, M2 trusted verdict, M3
runtime snapshot, provider contract, operation versions/contract chain and canonical resolution
digest with no fallback/latest retargeting; M0 factory handoff through `ef_runtime_predictor_create`.
Host arm64 Debug + tinycnn only; provider implementations and M14 facade out of scope.

### 2.10 Reliability & adaptive — M9 (12 functions, `ef_reliability.h`)

`ef_failure_classify`, `ef_retry_decide`, `ef_fallback_decide`, `ef_fallback_recovery_decide`,
`ef_adaptive_evaluate`, `ef_reliability_engine_create`, `ef_reliability_engine_destroy`,
`ef_reliability_engine_allow`, `ef_reliability_engine_record`,
`ef_reliability_engine_get_breaker`, `ef_reliability_engine_reset_breaker`,
`ef_reliability_publish_attempt`.

Features: failure taxonomy with owners and privacy mapping; bounded deterministic retries;
scoped circuit breakers; explicit approved fallback ladder with recovery dwell; pure adaptive
signals, hysteresis and unknown-conservative proposals; deterministic replay; privacy-safe M7
ERROR publication. Host fixture signals only; device thermal/pressure **Unverified**.

### 2.11 Streaming — M10 (18 functions, `ef_stream.h`)

`ef_stream_create`, `ef_stream_destroy`, `ef_stream_push`, `ef_stream_pop`,
`ef_stream_edge_drain`, `ef_stream_edge_stats`, `ef_stream_payload_view`,
`ef_stream_packet_serialize`, `ef_stream_packet_deserialize`, `ef_stream_packet_release`,
`ef_stream_processor_create`, `ef_stream_processor_destroy`, `ef_stream_process_poll`,
`ef_stream_processor_stats_get`, `ef_stream_result_pop`, `ef_stream_source_state`,
`ef_stream_source_event`, `ef_stream_source_command`.

Features: modality-neutral packet / clock / `GAP` / `EOS` / lifecycle / generation model; bounded
per-edge rings (latest-only / preserve / block) with exact drop/ownership metrics;
EdgeFlow-owned payload tokens with release-once; bounded stream processor driving M6 plans via
the M5 scheduler. Host fixture source only; physical camera / native buffer / zero-copy
**Unverified**.

---

## 3. Platform SDKs and bindings

| Surface | Where | What it exposes |
|---|---|---|
| **React Native / Expo SDK** | `bindings/react-native` (`@harsimranjit/edgeflow-sdk`, source 2.5.1; published 2.2.0) | TypeScript facades for M0 (`createEdgeFlow`, `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun`) and M1–M10 (`model.ts`, `sessions.ts`, `scheduler.ts`, `pipeline.ts`, `telemetry.ts`, `contract.ts`, `reliability.ts`, `stream.ts`); capability report (`CAPABILITY_REPORT`, all 11 rows M0–M10 verified); live reference camera component (`LIVE_REFERENCE_CAMERA_COMPONENT`); 3D AR lens component name (`AR_LENS_COMPONENT`); bundled Face Mesh descriptor (`BUNDLED_FACEMESH_MODEL`); 55 host tests. **144 of 151 C ABI functions bound** (7 unbound = M1 delegated-transfer callbacks). |
| **iOS native modules** | `bindings/react-native/native/ios/` | `EdgeFlowModule.mm` (M0 engine/predictor/predict + live stats), `EdgeFlowCameraView.mm` (AVCapture + Vision face landmarks + CoreGraphics effects: glasses/hat/paint/neon + live metrics), `EdgeFlowModelModule.mm` (M1–M3), `EdgeFlowRuntimeModule.mm` (M4–M10), `EdgeFlowARLensView.mm` (**ARKit face-tracked 3D USDZ lens + auto-fit**), `EdgeFlowBridge.h` (portable JSON⇄C-ABI conversion). Runtime archive `libedgeflow_runtime.a` compiled from 68 core sources, **151/151 header/archive symbols parity**. Expo config plugin copies sources, links frameworks (AVFoundation, ARKit, SceneKit), stages `facemesh.pte` + `aviator.usdz`. |
| **Android** | `bindings/android`, `scripts/build-android-*.sh`, `bindings/react-native/native/android/edgeflow_rn.cpp`, `examples/edgeflow-lens/android-native/` | Cross-compiled ExecuTorch + core for **arm64-v8a** (NDK 27.1): `libedgeflow_runtime.a` and `libedgeflow_android.so` (stripped ~6.7 MB, 151/151 `ef_*` exports) plus `libedgeflow_rn.so` (4 MB, JNI + core + ExecuTorch). JNI dispatch + Kotlin `EdgeFlow` (M0 subset) and `EdgeFlowModel` (M1–M3 subset) modules. **Verified on vivo V2420 (Android 15)**: trust verdict trusted, signed import, probe/resolve, real ExecuTorch predict 265 ms warm, M4 session lease execute, M7 telemetry. Not yet bound on Android: M4–M10 Kotlin module (`EdgeFlowRuntime`), CameraX live preview. |
| **iOS/Swift macOS & Android JVM reference bindings** | `bindings/ios`, `bindings/android` | Host-tested workflow facades (M0 workflow facade verified in host Android JVM, iOS Swift/macOS). |
| **Release/contract artifacts** | `bindings/contract/public-surface.v2.json`, `bindings/release/sdk-manifest.json`, `bindings/release/channels.json` | Public surface v2 contract (abi_status: v1 unchanged, additive symbol growth only; 151 exports; errors 0–19; domains; facade methods), SDK manifest, release channels. |

---

## 4. M14 SDK v2 facade, CLI and distribution

- **SDK v2 facade** (React Native 2.0.0 facades; Android/iOS facades updated for status codes 0–19,
  `EdgeFlowSdk` info/capability report; M1–M10 language methods gated).
- **CLI**: `core/tools/edgeflow_cli.cpp` — `edgeflow.cli.v1`.
- **Developer website**: `developer-website/` — 18 offline pages, 21 labeled samples.
- **M14 release gate**: `scripts/run_m14_release_gate.py` — PASS (host-limited SDK v2 slice;
  physical device / Expo dev build / registry **Unverified**; universal mobile release NO-GO).
- **W15 public distribution (ADR-0029)**: `docs/releases/`, `bindings/release/channels.json`,
  `.github/workflows/{publish-npm,deploy-pages,release-github}.yml`,
  `scripts/build_w15_release_assets.py`, `scripts/run_w15_release_gate.py`,
  `examples/sdk-demo/`, `docs/evidence/w15/`. Package `@harsimranjit/edgeflow-sdk@2.0.0` is
  proposed and not published; repository is `UNLICENSED`; npm publication blocked pending owner
  decisions; demo package is private/not published.

---

## 5. Examples and apps

| App | Path | Features |
|---|---|---|
| **EdgeFlow Lens** (consumer camera app) | `examples/edgeflow-lens` | iOS + Android app over SDK 2.2.0 (source targets 2.5.1). Tabs: **Camera** (start/pause/stop live camera; effects None, Aviator 3D, Glasses, Hat, Paint, Neon; landmark overlay; live metrics; 3D AR lens mode with ARKit face tracking, auto-fit Size/Height/Tint steppers, 3D tracking pill), **Discover** (AI Photo Coach: landmark-based composition/framing metrics and measurable tips from a photo or bundled sample), **Create** (Face Effects Studio: stickers/cutouts with effects, save), **Gallery** (local private gallery store), **Models** ("What you can install" catalog + bundled Face Mesh card + storage MB + 404-aware store UI + **on-device verification card** running M1/M2/M3: registry reconcile, signed trust verify, integrity SHA-256, import, activate, lease, compatibility, runtime probe, resolve; writes `verification-result.json`), **Diagnostics** (SDK/runtime identity, capability report, live metrics, smoke test), **Settings**. Dev/evidence-only env flags (`EXPO_PUBLIC_LENS_INITIAL_TAB`, `..._INITIAL_SETTINGS`, `..._EVIDENCE_PHOTO/CREATE/SAVE/VERIFY/AR3D`) default off. Android: labelled camera notice (live camera iOS-only in this build). |
| **Face Mesh RN example** | `examples/facemesh-rn-app` | Reference Expo app for Face Mesh on iOS; `scripts/build-ios-runtime.sh` builds the 68-source, 151-symbol `libedgeflow_runtime.a` for device and simulator. |
| **SDK demo** | `examples/sdk-demo` | Private demo package for W15 release assets. |
| **Native example** | `examples/native` | C ABI native usage example. |

**EdgeFlow Lens asset**: `assets/lenses/aviator/` — full `aviator.glb`/`aviator.usdz` (5,384 tris,
4 materials), front-only AR variant `aviator_ar.usdz`/`.glb` (temples trimmed, nose pads removed),
`preview.png`, `BRIEF.md`, `NOTES.md`. Trust dev assets in `assets/trust/`
(`facemesh.manifest.json`, `facemesh.root.json`, `facemesh.signed.json` — **development demo Ed25519
key**, key_id `lens-dev-1`, publisher `org.edgeflow.lens`, labelled as demo, not a production
trust root). Bundled `facemesh.pte` (2,470,068 B, sha256
`01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a`, float32 [1,3,192,192] CHW RGB
→ [1,1405] = 468×3 landmarks + presence).

**Lens device evidence** (`examples/edgeflow-lens/docs/evidence/`): iOS — device launch, tabs,
Photo Coach, Studio, live neon, interaction, creation sample, M1/M2/M3 verification JSON, Aviator
3D lens screenshots (`device-aviator-3d.png`); Android — `docs/evidence/android/device-vivo-smoke.txt`
(vivo V2420 raw C ABI smoke), `device-vivo-app-launch.png`, `device-vivo-camera-android.png`.

---

## 6. Tooling, tests and gates

- **Build**: CMake (`cmake -S . -B build && cmake --build build`), sanitizer lane
  (`-DEDGEFLOW_ENABLE_SANITIZERS=ON`), compile database script, `CMakePresets.json`.
- **Host tests**: `ctest` **67 / 67** (`ctest --test-dir build -R EdgeFlow`), C11 conformance
  suite compiled from public headers only.
- **Milestone gates** (all PASS, host arm64): `run_m2_trust_gate.py`, `run_m3_runtime_gate.py`,
  `run_m4_session_gate.py`, `run_m5_scheduler_gate.py`, `run_m6_pipeline_gate.py`,
  `run_m7_telemetry_gate.py`, `run_m8_contract_gate.py`, `run_m9_reliability_gate.py`,
  `run_m10_stream_gate.py`, `run_m14_release_gate.py`, `run_w15_release_gate.py`.
- **SDK tests**: React Native 55/55; EdgeFlow Lens JS tests 20/20 (package boundary + photo math).
- **Android build scripts**: `scripts/build-android-executorch.sh` (342 ninja targets),
  `scripts/build-android-runtime.sh` (68 sources, NDK 27.1, arm64-v8a, 16 KB pages, `--no-undefined`),
  JNI build `bindings/react-native/native/android/edgeflow_rn.cpp`, smoke
  `scripts/lens_android_smoke.cpp`.
- **Trust tooling**: `scripts/lens_manifest_tool.cpp`, `scripts/generate_lens_trust_asset.py`,
  `scripts/export_facemesh.py`.
- **Graph/context**: `graphify-out/` knowledge graph + `graphify` CLI workflows.
- **Decisions**: ADR-0001 buffer ownership through ADR-0029 W15 public distribution; detailed
  curriculum in `docs/curriculum/`, milestone reports in `docs/m0`..`docs/m10`, `docs/m14`,
  `docs/evidence/m*`.

---

## 7. What EdgeFlow does **not** do (and known limits)

- **Not supported**: compressed model archives (TAR.GZ/ZIP); TUF/PKI; multi-artifact model
  install; native in-flight cancellation (scheduler/pipeline cancel is queued or cooperative);
  M1 delegated-transfer callbacks in the RN SDK; callbacks/network/UI in telemetry; provider
  implementations and M14 facade for M8 contracts.
- **Not verified / open**: Android real-model E2E (G13) and physical Android device feasibility
  (G15) — no Android device involved in M1–M10 host gates; physical Android/iOS trust lanes for
  M2, execution lanes M3, session/lease lanes M4, scheduler/deadline M5, graph/branch M6,
  telemetry/overhead M7, contract/predictor lanes M8 on physical devices (host arm64 only);
  device thermal/pressure for M9; physical camera/native buffer/zero-copy for M10; Face Mesh live
  camera on Android (no CameraX view; JS camera placeholder); M4–M10 Kotlin modules on Android;
  Expo dev build / RN native module release / R8 device validation; registry publication and
  npm auth/scope ownership; manual website review; universal mobile release is NO-GO.
- **Android Lens currently**: app installs and runs (vivo V2420, Android 15), M0/M1–M3 native
  modules bound, M4–M10 facades available in JS but Android Kotlin wrapper does not expose them
  (reported as not available in UI); live AR camera shows notice instead of preview.
- **Resource accounting** is estimates only — not OS/GPU memory guarantees or OOM prevention.
- **Face Mesh model**: host + iOS device verified (iPhone 18 Pro, iOS 27.0.1, 20.7 fps live
  reference camera); `facemesh.pte` is exported for portable kernels; operator inventory unknown.
- **iOS AR 3D lens**: ARKit face tracking needs a TrueDepth front camera (all supported iPhone
  models); front-only mesh (no temples/pads) because front-camera ARKit has no occlusion mesh;
  lens placement is anchored to ARFaceAnchor with auto-fit from face-mesh width; effects run in
  ARKit mode separate from the EdgeFlow live Face Mesh camera (both need the front camera).

---

## 8. Quick references

- Public headers: `core/include/edgeflow/` (19 headers, 151 `EF_API` functions)
- Core sources: `core/src/api/` (11 API files), `core/src/{model,trust,runtime,adapter,session,scheduler,pipeline,telemetry,contract,reliability,stream,resource,compat}/`
- RN SDK: `bindings/react-native/` — `src/`, `test/`, `native/ios/`, `native/android/`, `plugins/withEdgeFlowNative.js`
- Android runtime builds: `ci-out/android-runtime/arm64-v8a/`, ExecuTorch libs: `ci-out/executorch-android-arm64/`; iOS runtime: `ci-out/ios-runtime/`
- Lens app: `examples/edgeflow-lens/` (App.tsx, `src/screens/*`, `src/edgeflow/*`, `assets/`, `docs/evidence/`)
- Docs: `AGENTS.md`, `docs/curriculum/`, `docs/decisions/`, `docs/evidence/`, `docs/releases/`
