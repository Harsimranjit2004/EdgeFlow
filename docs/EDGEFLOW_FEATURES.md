# EdgeFlow Package — Feature Inventory

What the **EdgeFlow SDK / package** can do for an app. This is a capabilities list for the
library itself (the C ABI + the React Native/native bindings), not for any single app or demo.

**Status legend**

| Mark | Meaning |
|---|---|
| ✅ | Implemented, host-tested and gated (host arm64 gates pass; 67/67 ctest) |
| 📱 | Also exercised on a physical device (iPhone 18 Pro / vivo V2420) |
| 🟡 | C ABI shipped + host-gated, but not yet bound in a language/platform binding |
| ⚠️ | Works, with a stated limitation (see notes) |
| ❌ | Not supported (deliberately absent) |

Package identity: C ABI **v1 frozen**, **151 exported `ef_*` functions**, 19 public headers
(`core/include/edgeflow/*.h`), C11 + C++17 clean, no exceptions cross the ABI, handles are opaque
tokens, borrowed input / EdgeFlow-owned output buffers, additive-only struct growth.

---

## 1. Engine & inference runtime — M0 ✅📱

- [x] Engine create/destroy with `max_sessions` and `storage_root`
- [x] ABI version, library version, status strings, last-error message (cleared on success)
- [x] Synchronous `predict` and asynchronous run lifecycle: `submit` → `poll` / `wait` / `cancel` →
  `result` → `release`
- [x] Predictor warm-up, input/output tensor spec discovery
- [x] Owned output buffers (`ef_buf_create`, `ef_buf_data`, `ef_buf_release`)
- [x] Status codes 0–19 (additive `EF_BUSY = 19`)

Functions (21): `ef_abi_version`, `ef_version`, `ef_engine_create`, `ef_engine_destroy`,
`ef_predictor_create`, `ef_predictor_destroy`, `ef_predictor_warm`, `ef_predictor_predict`,
`ef_predictor_input_spec`, `ef_predictor_output_spec`, `ef_predictor_submit`, `ef_run_poll`,
`ef_run_wait`, `ef_run_cancel`, `ef_run_result`, `ef_run_release`, `ef_buf_create`,
`ef_buf_data`, `ef_buf_release`, `ef_status_string`, `ef_last_error_message`.

## 2. Model management & model downloads — M1 ✅📱

- [x] Durable **model registry** (`create`, `destroy`, `reconcile` with corrupt-metadata report)
- [x] Manifest digest (`ef_model_manifest_digest`)
- [x] Local register (`ef_model_register`) and file import (`ef_model_import_file`)
- [x] **Catalog discovery** (`ef_model_catalog_discover`): records a remote candidate as
  `REMOTE_ONLY` with `source_ref` — metadata only
- [x] **Delegated model transfer state machine**: `transfer_begin`, `transfer_progress`,
  `transfer_complete`, `transfer_fail`, `transfer_cancel`, `transfer_status`, `transfer_release`
  — the platform provider owns the network bytes; the package owns state, ownership, duplicate
  conflict detection (`EF_CONFLICT`), and completion validation
  - ⚠️ There is **no HTTP client inside the package**: the host app/provider performs the actual
    download and reports progress/completion into the transfer machine.
  - ⚠️ The 7 transfer functions (and their callbacks) are **not bound** in the React Native SDK
    (so the JS package cannot itself run a delegated transfer yet; 144/151 functions bound)
- [x] Activation with generation counter (`ef_model_activate`), `ef_model_rollback`, `ef_model_remove`
- [x] Model **leases** (`acquire_lease`, `lease_release`) pinning exact version/variant
- [x] Model **cache**: `cache_stats`, `cache_set_quota`, `cache_evict`
- [x] Compatibility: `ef_model_check_compatible`, `ef_model_discover_compatible` against capability snapshots
- [x] Lookup / list / catalog (`ef_model_lookup`, `ef_model_list`)
- [x] Model variants are separate immutable identities (no silent substitution)
- ❌ Multi-artifact model install not supported

Functions (26): `ef_model_registry_create`, `ef_model_registry_destroy`,
`ef_model_registry_reconcile`, `ef_model_register`, `ef_model_import_file`, `ef_model_lookup`,
`ef_model_list`, `ef_model_remove`, `ef_model_activate`, `ef_model_rollback`,
`ef_model_acquire_lease`, `ef_model_lease_release`, `ef_model_cache_stats`,
`ef_model_cache_set_quota`, `ef_model_cache_evict`, `ef_model_manifest_digest`,
`ef_model_check_compatible`, `ef_model_discover_compatible`, `ef_model_catalog_discover`,
`ef_model_transfer_begin`, `ef_model_transfer_progress`, `ef_model_transfer_complete`,
`ef_model_transfer_fail`, `ef_model_transfer_cancel`, `ef_model_transfer_status`,
`ef_model_transfer_release`.

JS facade (`bindings/react-native/src/model.ts`): typed constants (`MODEL_STATE`,
`MODEL_VERDICT`, `TRUST_VERDICT`) and `EdgeFlowModel` methods mirroring the above (catalog
discover, register, import, activate, lease, rollback, remove, cache, reconcile, compat, trust,
integrity, runtime probe/resolve).

## 3. Trust, signing & integrity — M2 ✅📱

- [x] Ed25519 verify signed payload and signed manifest (`ef_trust_verify_ed25519`,
  `ef_trust_verify_manifest`, `ef_trust_signed_payload`)
- [x] App-pinned **trust store**: roots, minimum signature threshold, root rotation
  (`create`, `destroy`, `update_roots`), durable state `get_state` / `reset_state`
- [x] Freshness, replay protection, rollback-epoch and clock-skew floors with **fail-closed
  corrupt state** and explicit recovery
- [x] Streaming exact-size + SHA-256 **file integrity** check (`ef_integrity_verify_file`)
- [x] Hardened **uncompressed ustar TAR** bundle extraction
- [x] Signed model import (`ef_model_import_signed`) combining trust verdict + artifact ingest
- [x] Dedicated statuses `EF_UNTRUSTED`, `EF_ARCHIVE_REJECTED`
- ❌ Compressed archives (gzip/zip), TUF/PKI are out of scope

Functions (10): `ef_trust_store_create`, `ef_trust_store_destroy`, `ef_trust_store_get_state`,
`ef_trust_store_reset_state`, `ef_trust_store_update_roots`, `ef_trust_verify_ed25519`,
`ef_trust_verify_manifest`, `ef_trust_signed_payload`, `ef_integrity_verify_file`,
`ef_model_import_signed`.

## 4. Runtime adapter, capabilities & pinned resolution — M3 ✅📱

- [x] Runtime capability probe (`ef_runtime_probe_capabilities`)
- [x] Capability **snapshot** lifecycle: `finalize`, `serialize`, `is_stale` (tri-state
  known/unknown/unsupported with provenance, canonical snapshot key)
- [x] Exact model resolution (`ef_runtime_resolve_model`): requires M2 trust verdict for the exact
  manifest digest + M3 capability snapshot + M1 compatibility → immutable resolution
- [x] Resolved predictor creation (`ef_runtime_predictor_create`) through the ExecuTorch adapter
  behind the M0 predictor path
- [x] Internal adapter lifecycle seam + fake-adapter contract tests
- ⚠️ Operator inventory reported as **unknown (probe-needed)**; observed backend reported unknown
- ⚠️ Device-verified on iOS and Android arm64 ExecuTorch; host arm64 lanes

Functions (6): `ef_runtime_probe_capabilities`, `ef_runtime_capabilities_finalize`,
`ef_runtime_capabilities_is_stale`, `ef_runtime_capabilities_serialize`,
`ef_runtime_resolve_model`, `ef_runtime_predictor_create`.

## 5. Sessions, leases & resource governance — M4 ✅📱

- [x] Session manager (`create`, `destroy`, `get_stats`, `apply_memory_pressure`, `shutdown`)
- [x] Session lifecycle: `open`, `close`, `release`, `get_info`, `input_spec`, `output_spec`,
  `execute`
- [x] Opaque **lease tokens**: `lease_acquire`, `lease_execute`, `lease_release` (balanced,
  exact version pin)
- [x] Bounded pool / lease / global execution concurrency; serialized adapter calls
- [x] EdgeFlow **resource governor**: reservations, budgets, advisory memory pressure, idle-only
  eviction
- [x] Two-lease drain/close; explicit + automatic **quarantine** with close-and-reopen recovery
- [x] Single-flight session load
- ⚠️ Accounting is estimates only (not OS/GPU memory guarantees, not OOM prevention)

Functions (16): `ef_session_manager_create`, `ef_session_manager_destroy`,
`ef_session_manager_get_stats`, `ef_session_manager_apply_memory_pressure`,
`ef_session_manager_shutdown`, `ef_session_open`, `ef_session_close`, `ef_session_release`,
`ef_session_get_info`, `ef_session_input_spec`, `ef_session_output_spec`, `ef_session_execute`,
`ef_session_lease_acquire`, `ef_session_lease_execute`, `ef_session_lease_release`,
`ef_session_quarantine`.

## 6. Scheduler & admission control — M5 ✅

- [x] Single global scheduler (`create`, `destroy`, `get_stats`), bounded per-class queues, fixed
  worker set
- [x] Deterministic policy v1: class bands, priority, capped within-class aging, FIFO
- [x] Strict vs best-effort handling of unknown estimates
- [x] Deadline feasibility checks and queued expiry
- [x] Pre-dispatch M4 resource reservation with `EF_QUOTA` oversize/budget reasons and safe
  victim hints
- [x] Cancel: queued cancel and cooperative cancel with completion-wins semantics
- [x] Task API: `submit`, `cancel`, `task_status`, `task_wait`, `task_take_output`,
  `task_release`
- [x] Deterministic replay trace + negative controls
- ❌ Native in-flight cancellation not supported

Functions (9): `ef_scheduler_create`, `ef_scheduler_destroy`, `ef_scheduler_submit`,
`ef_scheduler_cancel`, `ef_scheduler_task_status`, `ef_scheduler_task_wait`,
`ef_scheduler_task_take_output`, `ef_scheduler_task_release`, `ef_scheduler_get_stats`.

## 7. Model-call DAG (pipelines) — M6 ✅

- [x] `ef_pipeline_compile` → immutable plan, `ef_pipeline_plan_digest`, `ef_pipeline_run`,
  `ef_pipeline_plan_destroy`
- [x] Schema v1 node kinds: `MODEL` (pinned model), allowlisted `OP` (identity, scale_bias),
  `AGGREGATE` (sum)
- [x] Static validation with cycle witness (500 fuzzed invalid rejects)
- [x] Fact gates per node: exact model version/digest, trust verdict, compatibility, snapshot
  staleness
- [x] Deterministic immutable plan digest
- [x] Synchronous caller-thread coordinator submitting every node to the M5 scheduler seam (no
  graph threads/worker pools); bounded in-flight
- [x] Deadlines and cancellation (pending/in-flight cancel unsupported as noted)
- [x] Stale/duplicate callback suppression
- [x] Refcounted typed buffer routing, fan-out / fan-in, bounded live intermediates
- [x] INT32 0/1 **conditional branches**, skip/merge semantics
- [x] Failure policies: fail-fast, allow-independent, tolerate
- [x] No retries (retries live in M9 reliability)
- [x] Deterministic replay trace hash + negative controls (cycle_bypass, early_release,
  second_scheduler)
- [x] Real TinyCNN model node through M5/M4 (host parity 1.19e-7)

Functions (4): `ef_pipeline_compile`, `ef_pipeline_plan_digest`, `ef_pipeline_plan_destroy`,
`ef_pipeline_run`.

JS facade (`src/pipeline.ts`): `PIPELINE_NODE_KIND`, `PIPELINE_FAILURE_POLICY`,
`PIPELINE_AGGREGATION_POLICY`, `PIPELINE_EDGE_KIND`, `PIPELINE_CONDITION`,
`PIPELINE_NODE_STATE`, `PIPELINE_RUN_STATUS`, `PIPELINE_DIAGNOSTIC_CODE` and the `EdgeFlowPipeline`
class (compile, plan digest, run, destroy plan).

## 8. Observability / telemetry — M7 ✅

- [x] Closed schema v1 with 16 fixed event codes; privacy allowlist validator rejects
  payloads/paths/user identifiers/free-form strings
- [x] Disabled-by-default early-return hooks (session/scheduler/pipeline)
- [x] Bounded ring 16..1024 overwrite-oldest with explicit overflow, sampling and invalid counters
- [x] Pull-based, off-by-default **export** with batch/rate/buffer bounds and per-record privacy
  revalidation
- [x] Histograms (queue, cold/warm, load, pipeline) with sample/drop/overflow counts, ≥20-sample
  p50/p95 upper bounds, measured/estimated/unknown provenance
- [x] Correlated spans: M6 run/node → M5 admission/task → M4 session
- [x] Read-only snapshot / report / inspect / run-inspection with incomplete/partial markers
- [x] Paired host overhead methodology
- ❌ No callbacks, network or UI in telemetry

Functions (9): `ef_telemetry_configure`, `ef_telemetry_destroy`, `ef_telemetry_emit`,
`ef_telemetry_validate_event`, `ef_telemetry_snapshot`, `ef_telemetry_report`,
`ef_telemetry_inspect`, `ef_telemetry_inspect_run`, `ef_telemetry_export_pull`.

## 9. Contracts, operations & predictor registry — M8 ✅

- [x] Closed explicit contract schema v1: `serialize` / `deserialize` / `digest` with canonical
  text round-trip, no semantic guessing
- [x] Four ordered validation layers: `validate` (structure), `validate_runtime` (capability),
  `validate_values`, `validate_outputs`, stable privacy-safe errors
- [x] Allowlisted operation runtime: `ef_operation_list`, `ef_operation_describe`,
  `ef_operation_execute` (`layout_nhwc_to_nchw_normalize` v1 with declared 1 copy / 1 allocation
  / bounded resource and downstream revalidation)
- [x] Immutable named **predictor registry**: `create`, `destroy`, `register_provider`,
  `register_spec`, `lookup`, `list`
- [x] Exact dependency resolution `ef_predictor_resolve` pinning model/version/digest, M2 trusted
  verdict, M3 runtime snapshot, provider contract, operation versions/contract chain and canonical
  resolution digest (no fallback / latest retargeting)
- [x] Predictor spec serialization (`ef_predictor_spec_serialize` / `deserialize`)
- [x] M0 factory handoff via `ef_predictor_create_from_resolution`
- ⚠️ Host arm64 Debug + tinycnn only; provider implementations and M14 facade out of scope

Functions (20): `ef_contract_serialize`, `ef_contract_deserialize`, `ef_contract_digest`,
`ef_contract_validate`, `ef_contract_validate_runtime`, `ef_contract_validate_values`,
`ef_contract_validate_outputs`, `ef_operation_list`, `ef_operation_describe`,
`ef_operation_execute`, `ef_predictor_registry_create`, `ef_predictor_registry_destroy`,
`ef_predictor_registry_register_provider`, `ef_predictor_registry_register_spec`,
`ef_predictor_registry_lookup`, `ef_predictor_registry_list`, `ef_predictor_resolve`,
`ef_predictor_create_from_resolution`, `ef_predictor_spec_serialize`,
`ef_predictor_spec_deserialize`.

## 10. Reliability & adaptive control — M9 ✅

- [x] Failure taxonomy with owners and privacy mapping (`ef_failure_classify`)
- [x] Bounded deterministic **retries** (`ef_retry_decide`)
- [x] Scoped **circuit breakers** (engine create/destroy/allow/record/get_breaker/reset_breaker)
- [x] Explicit approved **fallback ladder** + recovery dwell (`ef_fallback_decide`,
  `ef_fallback_recovery_decide`)
- [x] Pure **adaptive** signals with hysteresis and unknown-conservative proposals
  (`ef_adaptive_evaluate`)
- [x] Deterministic replay; privacy-safe M7 ERROR publication (`ef_reliability_publish_attempt`)
- ⚠️ Host fixture signals only; device thermal/pressure unverified

Functions (12): `ef_failure_classify`, `ef_retry_decide`, `ef_fallback_decide`,
`ef_fallback_recovery_decide`, `ef_adaptive_evaluate`, `ef_reliability_engine_create`,
`ef_reliability_engine_destroy`, `ef_reliability_engine_allow`, `ef_reliability_engine_record`,
`ef_reliability_engine_get_breaker`, `ef_reliability_engine_reset_breaker`,
`ef_reliability_publish_attempt`.

## 11. Streaming — M10 ✅

- [x] Modality-neutral packet / clock / `GAP` / `EOS` / lifecycle / generation model
- [x] Stream graph (`ef_stream_create` / `destroy`), push / pop, edge drain and edge stats
- [x] Bounded per-edge rings: latest-only / preserve / block with exact drop & ownership metrics
- [x] EdgeFlow-owned payload tokens with release-once semantics (`ef_stream_payload_view`,
  `ef_stream_packet_release`)
- [x] Packet serialization (`ef_stream_packet_serialize` / `deserialize`)
- [x] Bounded **stream processor** driving M6 plans via the M5 scheduler:
  `processor_create`, `processor_destroy`, `process_poll`, `processor_stats_get`, `result_pop`
- [x] Host fixture source command/event/state (`ef_stream_source_state`, `source_event`,
  `source_command`)
- ⚠️ Host fixture source only; physical camera / native buffer / zero-copy unverified

Functions (18): `ef_stream_create`, `ef_stream_destroy`, `ef_stream_push`, `ef_stream_pop`,
`ef_stream_edge_drain`, `ef_stream_edge_stats`, `ef_stream_payload_view`,
`ef_stream_packet_serialize`, `ef_stream_packet_deserialize`, `ef_stream_packet_release`,
`ef_stream_processor_create`, `ef_stream_processor_destroy`, `ef_stream_process_poll`,
`ef_stream_processor_stats_get`, `ef_stream_result_pop`, `ef_stream_source_state`,
`ef_stream_source_event`, `ef_stream_source_command`.

## 12. SDK surfaces you call from an app

### React Native / Expo package — `@harsimranjit/edgeflow-sdk`

| Module | What it gives an app | Bound in JS |
|---|---|---|
| `index.ts` | `SDK_VERSION`, `ABI_VERSION`, `SURFACE_VERSION`, `CAPABILITY_REPORT` (11 rows M0–M10), `createEdgeFlow`, `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun`, `EdgeFlowError`/`EdgeFlowStatus`/`RunState`, live camera reference constants (`LIVE_REFERENCE_CAMERA_COMPONENT`, `LIVE_FILTER_STYLES`), `BUNDLED_FACEMESH_MODEL`, `AR_LENS_COMPONENT` | ✅ |
| `model.ts` (`EdgeFlowModel`) | M1–M3: registry, catalog discover, import, signed import, trust store, integrity, runtime probe/snapshot, resolve, resolved predictor | ✅ (transfer callbacks unbound) |
| `sessions.ts` (`EdgeFlowSessionManager`) | M4 session manager/session/lease execute + M5 scheduler bridges | ✅ |
| `scheduler.ts` | M5 typed constants and option types | ✅ |
| `pipeline.ts` (`EdgeFlowPipeline`) | M6 DAG compile, digest, run, plan destroy | ✅ |
| `telemetry.ts` (`EdgeFlowTelemetry`) | M7 configure, emit, snapshot, report, inspect, export pull | ✅ |
| `contract.ts` (`EdgeFlowContracts`) | M8 contract validate/serialize/digest, operations list/describe/execute, predictor registry/resolve | ✅ |
| `reliability.ts` (`EdgeFlowReliability`) | M9 classify, retry, fallback, adaptive, breaker engine | ✅ |
| `stream.ts` (`EdgeFlowStream` / `EdgeFlowStreamProcessor`) | M10 stream graph, push/pop, packet codec, processor poll | ✅ |

- 144 of 151 C ABI functions bound in the RN SDK; **55 host tests**; capability report all 11 rows verified.
- Native bridges included in the package: iOS ObjC++ modules (`EdgeFlowModule`, `EdgeFlowModelModule`,
  `EdgeFlowRuntimeModule`, live camera view `EdgeFlowCameraView`, ARKit 3D lens view
  `EdgeFlowARLensView`), Expo config plugin (`withEdgeFlowNative.js`) that wires sources, frameworks
  and assets (`facemesh.pte`, `aviator.usdz`).
- Android: JNI dispatch (`native/android/edgeflow_rn.cpp`) + Kotlin modules `EdgeFlow` (M0) and
  `EdgeFlowModel` (M1–M3) bound and 📱 exercised on vivo V2420 (Android 15, arm64-v8a). Android
  Kotlin modules for M4–M10 (`EdgeFlowRuntime`) are **not yet written** 🟡.

### iOS 3D lens view (`EdgeFlowARLensView`, ARKit + SceneKit) 📱

- [x] ARKit `ARFaceTrackingConfiguration` on TrueDepth front camera, `ARSCNView` face anchors
- [x] USDZ 3D lens loaded from bundle and anchored to `ARFaceAnchor` (6DoF head pose)
- [x] Auto-fit from ARKit face mesh: scale, eye-line vertical seat, bridge depth; smoothed
- [x] Props: `active`, `paused`, `lensOpacity` (Tint), `lensScale`, `lensOffsetY`, `lensOffsetZ`;
  event `onTrackingChange {tracking, supported}`
- [x] Materials styled for ARKit lighting (gold rim, smoke lens alpha blending); front-only AR
  mesh (no temples/pads, since front-camera ARKit has no occlusion)
- ⚠️ ARKit lens mode takes the front camera, so it runs as a separate mode from the EdgeFlow
  `EdgeFlowCameraView` (AVCapture + Vision + ExecuTorch) pipeline; ARKit face tracking needs a
  TrueDepth camera (all Face ID iPhones)

### Platform status

| Platform | State |
|---|---|
| macOS / host arm64 | ✅ all 151 functions built + host tests 67/67, gates M2–M10, M14, W15 pass |
| iOS (iPhone 18 Pro, iOS 27.0.1) | 📱 runtime archive 151/151 symbols parity; live Face Mesh camera (20.7 fps), M1–M3 device verification card (trust trusted · signed import · ExecuTorch probe/resolve · integrity), AR 3D Aviator lens |
| Android (vivo V2420, Android 15, arm64-v8a) | 📱 cross-compiled ExecuTorch + core (`libedgeflow_android.so`, 151/151 exports); raw C ABI smoke on device (trust verdict trusted, signed import, probe/resolve, real inference ~265 ms warm, M4 session lease execute, M7 telemetry); app installed with native `EdgeFlow` + `EdgeFlowModel` modules; live camera view not implemented on Android yet ⚠️ |

## 13. Known package limitations (read before claiming a feature)

- ❌ No HTTP downloader inside the package — model download is **delegated transfer** (host owns
  bytes); RN SDK does not bind those 7 functions yet.
- ❌ Compressed model archives, TUF/PKI, multi-artifact install.
- ❌ Native in-flight cancel (scheduler/pipeline); queued + cooperative only.
- ❌ Telemetry has no callbacks/network/UI; off by default; pull export only.
- ❌ No camera capture, no 3D engine, no face/object detectors, no segmentation, no SLAM/AR
  world tracking, no optical flow **inside the EdgeFlow package** — those are app/OS-layer
  capabilities (Lens uses AVFoundation/Vision/ARKit on iOS; Stream M10 accepts frames from any
  host source but ships only a fixture source).
- ⚠️ Operator inventory unknown (probe-needed), observed backend unknown.
- ⚠️ Resource accounting = estimates only; no OOM prevention.
- ⚠️ M8 contracts/predictor host Debug + tinycnn only; provider implementations out of scope.
- ⚠️ M9 host fixture signals only (device thermal/pressure unverified).
- ⚠️ M10 physical camera / zero-copy unverified; fixture source only.
- ⚠️ Android: no CameraX live view, no M4–M10 Kotlin module, no npm-published Android build of the
  RN package; iOS device/real-model lanes verified, Android real-model E2E (G13) / physical device
  feasibility (G15) remain open in roadmap terms.
- ⚠️ npm publishing: package source is 2.5.1; registry publication blocked on npm auth/scope
  decisions (license is `UNLICENSED`); SDK 2.2.0 is the last published baseline.
- ⚠️ Development trust key in `examples/edgeflow-lens/assets/trust` is a demo key, not a
  production trust root.

## 14. Full ABI index (151 functions, by header)

`ef_core.h` 4 · `ef_predictor.h` 6 · `ef_run.h` 6 · `ef_buf.h` 3 · `ef_status.h` 2 ·
`ef_model.h` 26 · `ef_trust.h` 10 · `ef_runtime.h` 6 · `ef_session.h` 16 · `ef_scheduler.h` 9 ·
`ef_pipeline.h` 4 · `ef_telemetry.h` 9 · `ef_contract.h` 20 · `ef_reliability.h` 12 ·
`ef_stream.h` 18 — lists above cover all 151; run
`grep -hE "EF_API .* ef_" core/include/edgeflow/*.h` to re-derive.

Related docs: `AGENTS.md` (repo map), `docs/curriculum/ROADMAP.md`, `docs/decisions/ADR-0001..0029`,
`docs/releases/`, `bindings/contract/public-surface.v2.json` (machine-readable surface).
