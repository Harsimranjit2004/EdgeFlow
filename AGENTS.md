# AGENTS.md — working in this repository

EdgeFlow is an on-device ML orchestration SDK. This checkout is the **M0 vertical slice plus the
beginning of the public C ABI (W2)**. It is an engineering milestone, not a released SDK.

## Where the plan lives

Read these before starting work; they are the intent, while the code is the state.

| Path | What it is |
|---|---|
| `docs/curriculum/README.md` | Hierarchy: milestones → workshops → assignments, and the working agreement |
| `docs/curriculum/ROADMAP.md` | M0–M14 outcomes, P0/P1 delivery split, current position |
| `docs/curriculum/m0/w2/README.md` | The W2 catalogue A01–A12 and the invariants it guards |
| `docs/curriculum/m0/w2/A0X-*.md` | One page per assignment: deliverables, acceptance criteria, evidence |
| `docs/reference/` | Vendored **PROPOSED** upstream design docs — not normative; code and tests are |

Current position: **M0 closed with owner-approved scope exception (ADR-0017): Go. M1 (model life-cycle),
M2 (trust and integrity host/core slice), M3 (runtime adapter host/core slice), M4 (sessions and
leases host/core slice), M5 (scheduler and admission host/core slice), M6 (model-call DAG host/core
slice), M7 (observability host/core slice), M8 (contracts + predictor host/core slice), M9 (reliability + adaptive host/core slice), and M10
(streaming host/core slice) complete and merged to `main` (ADR-0018, ADR-0019, ADR-0020, ADR-0021,
ADR-0022, ADR-0023, ADR-0024, ADR-0025, ADR-0026, ADR-0027; former branches `m1-model-lifecycle`,
`m2-trust-integrity`, `m3-runtime-adapter`, `m4-sessions-leases`, `m5-scheduler-admission`,
`m6-model-call-dag`, `m7-observability`, `m8-contracts-predictor`, `m9-reliability-adaptive`, `m10-streaming`).**
Host + emulator/simulator gates pass; iOS real-model E2E and physical-device feasibility pass on an
iPhone 18 Pro (iOS 27.0.1, live face mesh 20.7 fps, `docs/evidence/w8/ios-device-*`). **Open /
Unverified:** Android real-model E2E (G13) and physical Android device feasibility (G15) remain
Unverified — no Android device is attached; ADR-0017 deferred them to M1, and M1–M10 were delivered on
host without a device, so they stay open and must be closed by Android device evidence before any
Android support claim (carry forward to M11 or whenever hardware is available). Physical Android/iOS
trust lanes for M2, execution lanes for M3, session/lease execution lanes for M4 and scheduler/deadline
behavior for M5 and graph execution/branch routing for M6, telemetry/overhead for M7 and contract/predictor lanes for
M8 (physical Android/iOS, emulators/simulators, Release and sanitizer-instrumented runtime archives,
models beyond tinycnn) are also Unverified (host arm64 only). EdgeFlow resource accounting is estimates, not
OS/GPU memory guarantees or OOM prevention. Do not claim Android device/real-model, mobile trust-lane
or mobile runtime-adapter/session support. Contracts live in
`docs/decisions/ADR-0001-buffer-ownership-contract.md` .. `ADR-0027-m10-streaming.md`;
M0 report/matrices in `docs/m0/`; evidence in `docs/evidence/{w8,m1,m2,m3,m4,m5,m6,m7,m8,m9,m10}/`. Current host suite:
`ctest` **67 / 67**, public ABI inventory **151 / 151** (M0 21 + M1 26 + M2 10 + M3 6 + M4 16 + M5 9 +
M6 4 + M7 9 + M8 20 + M9 12 + M10 18 additive functions), M2 gate `python3 scripts/run_m2_trust_gate.py` PASS, M3 gate
`python3 scripts/run_m3_runtime_gate.py` PASS, M4 gate `python3 scripts/run_m4_session_gate.py` PASS,
M5 gate `python3 scripts/run_m5_scheduler_gate.py` PASS, M6 gate `python3 scripts/run_m6_pipeline_gate.py`
PASS, M7 gate `python3 scripts/run_m7_telemetry_gate.py` PASS, M8 gate
`python3 scripts/run_m8_contract_gate.py` PASS, M9 gate `python3 scripts/run_m9_reliability_gate.py` PASS, M10 gate `python3 scripts/run_m10_stream_gate.py` PASS, M14 release gate `python3 scripts/run_m14_release_gate.py` PASS (host-limited SDK v2 slice; physical device/expo dev build/registry Unverified; universal mobile release NO-GO).
**M1 model management** lives in
`core/include/edgeflow/ef_model.h`, `core/src/model/`, `core/src/api/c_api_model.cpp` (5 additive
status codes; facades remain on the frozen 21-function M0 boundary; multi-artifact install
unsupported) with curriculum pages in `docs/curriculum/m1/`. **M2 trust & integrity** lives in
`core/include/edgeflow/ef_trust.h`, `core/src/trust/`, `core/src/api/c_api_trust.cpp` (Ed25519
signed metadata over canonical payload, app-pinned trust roots/threshold/rotation, durable
freshness/replay/rollback-epoch/clock floors with fail-closed corrupt state + explicit recovery,
streaming exact-size/SHA-256 integrity, hardened uncompressed ustar TAR bundle extraction,
`ef_model_import_signed`; statuses `EF_UNTRUSTED`/`EF_ARCHIVE_REJECTED`; compressed archives and
TUF/PKI out of scope) with pages in `docs/curriculum/m2/` and gate evidence in `docs/m2/` +
`docs/evidence/m2/`. **M3 runtime adapter** lives in `core/include/edgeflow/ef_runtime.h`,
`core/src/adapter/runtime_adapter.h`, `core/src/runtime/runtime_capabilities.{h,cpp}`,
`core/src/adapter/executorch/executorch_runtime_adapter.{h,cpp}`,
`core/src/adapter/runtime_provider.{h,cpp}`, `core/src/api/c_api_runtime.cpp` (internal adapter
lifecycle seam + fake contract tests, provenance-bearing tri-state capability snapshot with canonical
snapshot key/staleness/serialization, pinned model/runtime resolver `ef_runtime_resolve_model`
requiring an M2 trust verdict for the exact manifest digest, and `ef_runtime_predictor_create`
loading the exact pinned M1 artifact through the ExecuTorch adapter behind the existing M0 predictor
path; operator inventory unknown/probe-needed, observed backend unknown, host arm64 only) with pages
in `docs/curriculum/m3/` and gate evidence in `docs/m3/` + `docs/evidence/m3/`. **M4 sessions &
leases** lives in `core/include/edgeflow/ef_session.h`, `core/src/session/session_manager.{h,cpp}`,
`core/src/session/session_tokens.{h,cpp}`, `core/src/api/c_api_session.cpp` (keyed session state
machine + single-flight load, opaque lease tokens with balanced acquire/release and exact version pin,
bounded pool/lease/global execution concurrency with serialized adapter calls, EdgeFlow resource
governor reservations/budget with advisory memory pressure and idle-only eviction, two-lease
drain/close, explicit+automatic quarantine with close+reopen recovery, additive status `EF_BUSY=19`;
host arm64 accounting estimates only; M5 scheduler absent by design) with pages in
`docs/curriculum/m4/` and gate evidence in `docs/m4/` + `docs/evidence/m4/`. **M5 scheduler &
admission** lives in `core/include/edgeflow/ef_scheduler.h`, `core/src/scheduler/scheduler_policy.{h,cpp}`,
`core/src/scheduler/scheduler.{h,cpp}`, `core/src/scheduler/scheduler_tokens.{h,cpp}`,
`core/src/api/c_api_scheduler.cpp` (single global scheduler with bounded per-class queues and fixed
worker set, deterministic policy v1 class bands/priority/capped within-class aging/FIFO, strict vs
best-effort unknown estimates, deadline feasibility and queued expiry, M4 ResourceGovernor reservation
before dispatch with EF_QUOTA oversize/budget reasons + safe victim hints, queued/running/cooperative
cancellation with completion-wins semantics, task wait/status/output/release tokens, deterministic
replay trace + negative controls; host arm64 estimates only; native in-flight cancel unsupported) with
pages in `docs/curriculum/m5/` and gate evidence in `docs/m5/` + `docs/evidence/m5/`. **M6 model-call DAG**
lives in `core/include/edgeflow/ef_pipeline.h`, `core/src/pipeline/pipeline_internal.h`,
`core/src/pipeline/pipeline_compiler.cpp`, `pipeline_router.cpp`, `pipeline_executor.cpp`,
`core/src/api/c_api_pipeline.cpp` (bounded schema v1 MODEL pinned nodes + allowlisted OP identity/
scale_bias + AGGREGATE sum; static validation with cycle witness, exact model/trust/compat/stale fact
gates, deterministic immutable plan digest; synchronous caller-thread coordinator submitting every
node to the single M5 scheduler seam with no graph threads/worker pools, bounded in-flight, deadline/
cancellation with pending unsupported in-flight cancel, stale/duplicate callback suppression;
refcounted typed buffer routing/fan-out/fan-in and bounded live intermediates; INT32 0/1 conditional
branches, skip/merge semantics, fail-fast/allow-independent/tolerate policies, no retries; 500 fuzzed
invalid rejects, deterministic replay trace hash and negative controls cycle_bypass/early_release/
second_scheduler; real TinyCNN model node through M5/M4 with host parity 1.19e-7) with pages in
`docs/curriculum/m6/` and gate evidence in `docs/m6/` + `docs/evidence/m6/`. **M7 observability**
lives in `core/include/edgeflow/ef_telemetry.h`, `core/src/telemetry/telemetry_internal.h`,
`core/src/telemetry/telemetry_hub.cpp`, `core/src/api/c_api_telemetry.cpp`, with one-way hooks in
`core/src/session/session_manager.cpp`, `core/src/scheduler/scheduler.cpp`, and
`core/src/pipeline/pipeline_executor.cpp` (closed schema v1 with 16 fixed event codes and privacy
allowlist validator rejecting payloads/paths/user identifiers/free-form strings; disabled-by-default
early-return hooks; bounded ring 16..1024 overwrite-oldest with explicit overflow/sampling/invalid
counters; pull-based off-by-default export with batch/rate/buffer bounds and per-record privacy
revalidation; separate queue/cold-warm/load/pipeline histograms with sample/drop/overflow counts,
>=20-sample p50/p95 upper bounds and measured/estimated/unknown provenance; correlated M6 run/node ->
M5 admission/task -> M4 session spans; read-only snapshot/report/inspect/run-inspection with
incomplete/partial markers; paired host overhead methodology; no callbacks/network/UI) with pages in
`docs/curriculum/m7/` and gate evidence in `docs/m7/` + `docs/evidence/m7/`. **M8 contracts + predictor**
lives in `core/include/edgeflow/ef_contract.h`, `core/src/contract/{contract_engine.h,contract_engine.cpp,
predictor_registry.h,predictor_registry.cpp}`, `core/src/api/{c_api_contract.cpp,
c_api_contract_predictor.cpp}` (closed explicit contract schema v1 with canonical text round-trip/
digest and no semantic guessing; four ordered validation layers structure/static types/runtime
capability/instance values-outputs with stable privacy-safe errors; allowlisted
`layout_nhwc_to_nchw_normalize` v1 conversion with declared 1 copy/1 allocation/bounded resource and
downstream revalidation; immutable named predictor registry + input-provider metadata; exact
dependency resolution pinning model/version/digest, M2 trusted verdict, M3 runtime snapshot,
provider contract, operation versions/contract chain and canonical resolution digest with no
fallback/latest retargeting; M0 factory handoff through `ef_runtime_predictor_create`; host arm64
Debug + tinycnn only; provider implementations and M14 facade out of scope) with pages in
`docs/curriculum/m8/` and gate evidence in `docs/m8/` + `docs/evidence/m8/`. **M9 reliability + adaptive**
lives in `core/include/edgeflow/ef_reliability.h`, `core/src/reliability/reliability.{h,cpp}`,
`core/src/api/c_api_reliability.cpp` (failure taxonomy/owners/privacy, bounded deterministic retries,
scoped circuit breakers, explicit approved fallback ladder + recovery dwell, pure adaptive
signals/hysteresis/unknown-conservative proposals, deterministic replay, privacy-safe M7 ERROR
publication; host fixture signals only; device thermal/pressure Unverified) with pages in
`docs/curriculum/m9/` and gate evidence in `docs/m9/` + `docs/evidence/m9/`. **M10 streaming** lives in
`core/include/edgeflow/ef_stream.h`, `core/src/stream/stream_engine.{h,cpp}`, `core/src/api/c_api_stream.cpp`
(modality-neutral packet/clock/GAP/EOS/lifecycle/generation, bounded per-edge rings latest-only/preserve/block
with exact drop/ownership metrics, EdgeFlow-owned payload tokens release-once, bounded stream processor driving
M6 plans via M5 scheduler; host fixture source only; physical camera/native buffer/zero-copy Unverified) with
pages in `docs/curriculum/m10/` and gate evidence in `docs/m10/` + `docs/evidence/m10/`. **M14 SDK v2**
lives in `bindings/contract/public-surface.v2.json`, `bindings/release/sdk-manifest.json`, updated
Android/iOS/React Native 2.0.0 facades (status codes 0–19, `EdgeFlowSdk` info/capability report; M1–M10
language methods gated), `core/tools/edgeflow_cli.cpp` (`edgeflow.cli.v1`), `developer-website/` (18
offline pages, 21 labeled samples) and `scripts/run_m14_release_gate.py` + `docs/evidence/m14/` (ADR-0028;
physical Android/iOS device, Expo dev build/native module, registry publication and manual website
review remain Unverified; universal mobile release NO-GO). Remaining host-side follow-ups are documented
scope notes (mobile binding/facade exposure of M1–M10 APIs, multi-artifact
install, compressed archives, operator inventory extraction, large-model arena sizing, physical
Android G13/G15); the FaceMesh example lives in `examples/facemesh-rn-app/`
(`docs/examples/face-mesh.md`). **EdgeFlow Lens** — the consumer AI camera app over published SDK 2.2.0
(live Face Mesh AR filters, Photo Coach, Face Effects Studio, local gallery, verified pack store; iOS-only,
M1–M10 bindings gated, Phase 0 docs in `examples/edgeflow-lens/docs/phase0/`, physical iPhone 18 Pro evidence in
`examples/edgeflow-lens/docs/evidence/ios/`) — lives in `examples/edgeflow-lens/`.

## Build and test

```bash
# Core library + all EdgeFlow tests (no ExecuTorch required for these targets)
cmake -S . -B build && cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure

# Editor/LSP compile database (clangd, cpptools). Run after adding a source file.
./scripts/setup_compile_commands.sh

# Everything (needs the ExecuTorch checkout + its Debug archives under third_party/executorch/cmake-out)
ctest --test-dir build --output-on-failure

# Instrumented lane
cmake -S . -B build-sanitize -DEDGEFLOW_ENABLE_SANITIZERS=ON
cmake --build build-sanitize && ctest --test-dir build-sanitize -R EdgeFlow --output-on-failure
```

Note: the root `CMakeLists.txt` calls `find`-style existence checks on the ExecuTorch archives at
configure time, so a fresh configure fails on a machine without them. The `build/` directory that
ships with this checkout is already configured; prefer building into it, or configure with the
`EXECUTORCH_*_LIBRARY` cache variables pointed at a real checkout.

## Invariants you must not break

1. **The public headers are the product.** `core/include/edgeflow/*.h` is C11 and C++17 clean, and
   nothing from `core/src/` may appear in them.
2. **No exception crosses the ABI.** Every `extern "C" EF_API` entry point goes through
   `edgeflow::error::boundary`.
3. **Handles are tokens, never pointers to objects.** A caller-supplied handle is a map key. Never
   dereference it.
4. **A caller's success must clear the last error.** `boundary` clears on entry; do not leave a stale
   message behind on the happy path.
5. **Struct growth is additive.** New fields go at the end of a public struct with a
   `struct_version` bump; a function signature change is a soname change.
6. **Borrowed input, owned output.** Input bytes are borrowed for the duration of a call; output bytes
   are copied into an EdgeFlow `Buffer` and released by exactly one owner.
7. **Validate tensor metadata without touching `descriptor->data`.** Hostile sizes must produce a
   status, not a read.

## Testing conventions

* One test binary per concern, registered with `add_test` in the root `CMakeLists.txt`.
* `tests/conformance/` compiles as **C11** and uses only the public headers — that is what makes it a
  conformance test rather than a unit test.
* Negative paths are first-class: for every status code a public function can return, there is a test
  that reaches it.
* `tests/smoke_test.cpp` is stale (expects version `0.1.0`, is not registered in CMake). Do not
  resurrect it; extend the registered tests instead.

## Context graph

`graphify-out/` holds a knowledge graph of this repository (code + curriculum + design docs). It is
gitignored and regenerable.

```bash
graphify query "how does a buffer reach the caller"      # broad traversal
graphify def ef_engine_create                              # file:line
graphify callers register_engine --depth 2                 # impact
graphify explain "HandleTable"                             # neighbourhood
graphify update .                                           # after code changes (no LLM)
```

Ask the graph first for structural questions, then `read_file` the lines it points at.

## Style

C++17, no exceptions out of the ABI, `snake_case` for the C surface, `PascalCase` types and
`camelCase`/`snake_case` internals matching the file you are in. Comments explain *why* a constraint
exists, not what the next line does — the current code is the model to follow.

## W15 public distribution (ADR-0029)

`docs/releases/`, `bindings/release/channels.json`, `.github/workflows/{publish-npm,deploy-pages,release-github}.yml`, `scripts/build_w15_release_assets.py`, `scripts/run_w15_release_gate.py`, `examples/sdk-demo/` and `docs/evidence/w15/` hold the release-channel/readiness pipeline. Package `@harsimranjit/edgeflow-sdk@2.0.0` is proposed and **not published**; repository lacks LICENSE (`UNLICENSED`) and npm authentication/scope ownership is unconfirmed, so public npm/Pages/Release publication is blocked pending owner decisions. Demo package `examples/sdk-demo/` is private/not published. Physical Android/iOS device, Expo dev build/RN native module, M14 simulator/emulator, R8 device validation, real mobile runtime and manual website review remain Unverified.
