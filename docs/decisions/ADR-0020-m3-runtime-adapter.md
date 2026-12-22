# ADR-0020 — M3 Runtime Adapter (host/core slice)

**Status:** accepted · **Date:** 2026-12-22 · **Owner:** Harsimranjit Singh
**Supersedes/extends:** ADR-0005 (ExecuTorch adapter), ADR-0006/ADR-0007 (compatibility vocabulary and capability report), ADR-0018 (M1), ADR-0019 (M2)

## Context

M0 exposed a runtime-neutral predictor path through a minimal internal `ExecutionInterface` and a real ExecuTorch adapter selected by a model-path resolver. M1 added the model registry/manifest/compatibility snapshot C ABI (`ef_model_*`) and M2 added signed-metadata trust and integrity (`ef_trust_*`, `ef_integrity_*`), but the M0 predictor path did not consume M1 registry records and there was no pinned model/runtime resolution API. M3 closes that gap on the host for the existing ExecuTorch 1.5.0 adapter without changing the public ABI break, exposing vendor types, or claiming mobile device support.

## Decision

### A01 — Internal runtime adapter boundary and lifecycle

* New internal seam `core/src/adapter/runtime_adapter.h`: `RuntimeAdapter` with explicit identity, probe, validate (pinned artifact), load (same pinned artifact), warm, execute (borrowed input, owned output), close and state machine `Created -> Validated -> Loaded -> Closed` (close idempotent). One adapter instance owns one runtime context/model load.
* `PinnedModelArtifact` carries `model_id`, `version`, `variant`, `manifest_digest`, artifact path, SHA-256, exact size and format; the adapter never resolves `latest`, downloads, or mutates registry state.
* `RuntimeAdapterExecution` bridges the seam onto the M0 `ExecutionInterface` used by `Predictor`; Predictor serialises calls; the bridge closes the adapter on destruction if not already closed.
* A process-wide provider (`runtime_provider.h/.cpp`) stores an opaque adapter factory + capability probe registered by the ExecuTorch adapter translation unit. No public vendor selector exists. The core library stays runtime-free.
* Adapters are synchronous at the core boundary; language/platform wrappers may marshal asynchronously. Vendor headers/types/errors stay inside adapter `.cpp` files. Fake adapter contract tests cover valid lifecycle, out-of-order calls, invalid artifact, pinned mismatch, load/warm/execute failures, duplicate close, output ownership and provider registration.

### A02 — Capabilities and provenance

* Additive C ABI `ef_runtime_capabilities_t` (`EF_RUNTIME_CAPABILITIES_VERSION = 1`) carries runtime id/version/build id/report version/ABI/semver, source, confidence (0..100), tri-state capability facts (`EF_CAPABILITY_UNKNOWN/UNSUPPORTED/SUPPORTED`), formats/precisions/dtypes, explicit `operator_inventory_known` flag, configured backend and observed backend.
* Only facts with direct adapter evidence are `SUPPORTED` (CPU via device-feature evidence; FP16 only if dtype evidence says supported). Everything the adapter cannot prove stays `UNKNOWN`. Operator inventory is `operator_inventory_known = 0` because M0/M3 have no approved extraction; every operator lookup remains UNKNOWN/probe-needed, never unsupported. GPU/NPU/NNAPI/CoreML/XNNPACK/QNN/Vulkan/dynamic shapes stay UNKNOWN.
* Configured backend is `"cpu"` (build/configuration preference) and observed backend is `"unknown"` (no runtime instrumentation proves placement); they are distinct fields and serialized separately.
* `ef_runtime_probe_capabilities` returns `EF_NOT_SUPPORTED` when no adapter provider is registered, never a permissive default.
* `ef_runtime_capabilities_finalize` validates facts and writes `snapshot_key = SHA-256(canonical core text)`. `ef_runtime_capabilities_serialize` emits deterministic canonical text including the snapshot key; `ef_runtime_capabilities_is_stale` reports 1 when `snapshot_key` or runtime identity (runtime_id/version/build_id/report_version) differ. Any fact change requires re-finalization; malformed/unfinalized payloads are rejected.

### A03 — Model/runtime compatibility and resolver

* `ef_runtime_resolve_model` requires an M1 registry, exact model id/version/variant, a valid M2 trust verdict for the exact record manifest digest, and either a finalized runtime capability snapshot or `NULL` (probe the registered provider; unavailable -> `EF_NOT_SUPPORTED`).
* Hard eligibility: record state must be `INSTALLED`; trust verdict must be `TRUSTED` with matching `manifest_digest`; expected manifest digest (optional prior pin) must match or reason `DIGEST_CHANGED`; pinned artifact blob must exist (otherwise `ARTIFACT_MISSING`); M1 compatibility evaluation runs against a model snapshot built from the runtime capabilities; required operators with unknown inventory yield `PROBE_NEEDED` + `OPERATOR_UNKNOWN` (never automatically selected); leaked/listed unsupported operator adds `OPERATOR_LISTED_UNSUPPORTED` plus M1 reason; stale snapshot relative to the live provider yields `PROBE_NEEDED` + `STALE_SNAPSHOT`. Any hard failure yields `INCOMPATIBLE`; probe-only reasons yield `PROBE_NEEDED`; only `COMPATIBLE` with zero reasons is eligible.
* Reasons combine M1 `EF_MODEL_REASON_*` bits with M3 bits in the upper 16 bits (`EF_RUNTIME_REASON_*`). Resolution pins exact model/version/variant/digest/artifact sha/size/runtime identity/build/snapshot_key/state/verdict/reasons/detail. No fallback variant, precision or backend substitution; no network/download/install side effects; no registry mutation.
* Missing model identity returns `EF_NOT_FOUND`; argument/structure/digest malformation returns `EF_INVALID_ARGUMENT`.

### A04 — Production adapter integration

* New `ExecuTorchRuntimeAdapter` (`core/src/adapter/executorch/executorch_runtime_adapter.{h,cpp}`) implements the lifecycle seam using the existing ExecuTorch 1.5.0 adapter (pinned `985c1cec` Debug archives from M0 evidence). `validate` checks pinned identity fields, `pte` format, file existence/regular/size; `load` constructs the real adapter and captures runtime-declared tensor specs; `execute` returns EdgeFlow-owned buffer copies; `close` releases runtime objects in reverse order and is idempotent. Errors map to stable EdgeFlow statuses with safe causes; no exceptions cross the C ABI.
* `ef_runtime_predictor_create` re-verifies the pinned registry record (state/digest/artifact path/sha/size), runtime identity and live capability snapshot, validates+loads the pinned artifact via the provider, compares runtime-declared input/output tensor contracts with the pinned manifest (dtype/rank/sequence dims; disagreement -> `EF_NOT_SUPPORTED` and adapter closed), then constructs the M0 `Predictor` over the bridge and registers a normal `ef_predictor_t`. The existing M0 predictor ABI/behavior is unchanged; `ef_predictor_warm/input_spec/output_spec/predict/ef_run_*` work on the handle.
* Stale record digest/artifact/runtime/snapshot state returns `EF_STALE`; vanished record `EF_NOT_FOUND`; missing provider `EF_NOT_SUPPORTED`. Partial load/validation failures close the adapter exactly once; active/held output buffers remain owned by their `Buffer` owners after later runs or predictor/adapter destruction.
* The 16-bit/32-bit safe-causes rule, borrowed-input/owned-output contract and handle-token rule (ADR-0001, ADR-0004) are unchanged.

### A05 — Conformance and evidence

* `tests/unit/test_runtime_adapter.cpp` (fake contract seam/bridge/provider) and `tests/unit/test_runtime_capabilities.cpp` (provenance/serialization/staleness) run without ExecuTorch include paths.
* `tests/conformance/test_runtime_abi.c` compiles as C11 against public headers only, registers the real ExecuTorch provider via test support, imports signed tinycnn fixtures (non-production M3 fixture keys generated by `scripts/generate_m3_runtime_fixtures.py`), resolves pinned models against probed capabilities/trust verdicts, executes TinyCNN through `ef_runtime_predictor_create` + `ef_predictor_predict`, compares output against the approved golden (`models/expected.f32`) with atol `1e-5` / rtol `1e-4`, and tests ownership across second run/destroy, repeated lifecycle, unknown operators, untrusted/digest-mismatched/not-installed/missing-artifact candidates, stale snapshots, malformed arguments, adapter/manifest disagreement, stale pins, and provider unavailability. Machine-readable `M3_CASE`/`M3_METRIC` lines drive `scripts/run_m3_runtime_gate.py`.
* Gate requires all 13 machine-readable cases PASS, both unit suites, full host `ctest` **53/53**, public ABI inventory **63/63**, header runtime-neutrality scan, and log privacy scan; writes `docs/evidence/m3/{runtime-gate.json,m3-conformance.log}` with source revision/hashes/platform/metrics/permitted claims/unverified rows.
* Compatibility matrix (`docs/m3/runtime-gate-matrix.md`) binds claims to exact tuple (tinycnn.pte sha256/size, model/version/variant, manifest digest, runtime ExecuTorch 1.5.0+985c1cec host Debug, host macOS arm64). **Unverified:** physical Android/iOS execution, Android emulator, iOS simulator, Release runtime, sanitizer-instrumented runtime archives, any model/operator outside tinycnn. Host success is not mobile evidence.

## Public ABI additions (additive v1)

`core/include/edgeflow/ef_runtime.h` adds 6 `EF_API` exports (total inventory 63): `ef_runtime_probe_capabilities`, `ef_runtime_capabilities_finalize`, `ef_runtime_capabilities_serialize`, `ef_runtime_capabilities_is_stale`, `ef_runtime_resolve_model`, `ef_runtime_predictor_create`. No existing symbol, signature or struct layout changed; no new status codes; no vendor type or header appears in `core/include/edgeflow/`. ADR-0011 frozen 21-function facade boundary is unchanged (facades do not call these new functions in M3).

## Alternatives considered

* **Reuse M1 compatibility API only** — rejected: it has no operator-inventory-known tri-state, provenance/freshness snapshot key, pinned artifact identity/staleness checks or adapter loading path.
* **Put ExecuTorch capability probe in core library** — rejected: violates runtime-free core and public-header invariants; provider seam keeps runtime private to the adapter target.
* **Auto-select fallback variant/backend or load newest active version** — rejected (A03 prohibits silent substitution/rollback; active pointer changes must not change a pinned run).
* **Run on Android/iOS to extend claims** — not possible in this environment (no Android device; no iOS device run in this slice); stays Unverified.
* **Use configured backend as observed backend** — rejected: build configuration is not proof of placement; observed stays unknown until instrumentation proves it.

## Consequences / risks

* Resolver depends on a caller-supplied M2 trust verdict for the exact manifest digest; callers that skip trust verification cannot resolve installed models through M3 (intentional fail-closed).
* Capability snapshots have no TTL; staleness is detected by comparing `snapshot_key`/identity against the live provider. Providers that cannot probe return `EF_NOT_SUPPORTED`.
* Operator inventory remains unknown, so any manifest requiring operators yields `PROBE_NEEDED` and cannot be auto-selected; this is honest but blocks operator-gated models until an approved extraction exists.
* ExecuTorch adapter's method/temp arena defaults remain ~4 MiB/1 MiB (same as M0); large models still require future arena configuration work.
* M3 is host/core only; mobile facades and physical device execution remain future work (M14 / device-available milestone).

## Evidence / references

* Tests: `EdgeFlowRuntimeAdapterUnitTest`, `EdgeFlowRuntimeCapabilitiesUnitTest`, `EdgeFlowRuntimeAbiTest` (13 cases; TinyCNN max abs error `2.23517418e-08` on host arm64).
* Gate: `python3 scripts/run_m3_runtime_gate.py`; evidence `docs/evidence/m3/`.
* Report/matrix: `docs/m3/runtime-gate-report.md`, `docs/m3/runtime-gate-matrix.md`.
* Curriculum: `docs/curriculum/m3/README.md` + A01–A05 pages; milestone `docs/curriculum/milestones/M03-runtime-adapter.md`.
