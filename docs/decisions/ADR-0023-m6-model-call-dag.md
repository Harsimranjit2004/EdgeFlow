# ADR-0023 — M6 Pipeline Boundary and Model-Call DAG

**Status:** accepted (owner-supplied M6 assignment guides; roadmap M6 = Model-Call DAG confirmed; P3 grouping subject to M7/M8 split as in ROADMAP) · **Date:** 2026-12-22 · **Owner:** Harsimranjit Singh
**Extends:** ADR-0018 (M1 pinned model identity), ADR-0019 (M2 trust), ADR-0020 (M3 runtime adapter/resolver), ADR-0021 (M4 sessions/leases/accounting), ADR-0022 (M5 single scheduler)

## Pipeline-boundary decision

M6 is **only a narrow, bounded, versioned model-call DAG**: MODEL invocation nodes + allowlisted pure operations + deterministic aggregation. It is NOT a general media graph, Airflow-like workflow engine, streaming producer/consumer graph, arbitrary code/manifest execution engine, or full M8 predictor/contract registry. The descriptor is a declarative immutable pipeline record; M1 registry owns model/version identity; the compiled plan owns immutable schedule/pins; each run owns per-execution values. Pipeline/model records and predictor/session instances remain separate.

Approved node kinds: `MODEL`, `OP` (allowlist `identity`, `scale_bias`), `AGGREGATE` (allowlist `sum`, deterministic declared-port order, `require_all` or `allow_skipped`). No arbitrary operation/script names, no dynamic registration, no executable code fields. Conditions are declared INT32 rank-1 shape [1] 0/1 metadata on CONDITION edges (`TRUE`/`FALSE`); predicate errors fail explicitly. Schema v1 is compatibility-versioned; unknown schema version/unknown critical fields/unknown flags are rejected, not ignored. M8 type contracts and M7 observability schema remain future extension points (not invented here). Static shapes only in v1 (exception: no dynamic shapes).

**Workers:** M6 creates no threads/worker pools and never bypasses M5. Every node task is submitted through the injected scheduler seam (production adapter = one global M5 `Scheduler`); the coordinator runs synchronously on the caller thread.

## Schema and limits (A01)

* Public additive header `core/include/edgeflow/ef_pipeline.h` (4 exports; inventory 92): `ef_pipeline_compile`, `ef_pipeline_plan_digest`, `ef_pipeline_plan_destroy`, `ef_pipeline_run`.
* Descriptor: `pipeline_id` (printable <=64), immutable `pipeline_version` (>0), `schema_version=1`, graph default failure policy (`fail_fast`/`allow_independent`/`tolerate`), flags=0, nodes, edges, graph outputs, opaque metadata (<=4096 B, hashed into plan identity).
* Bounds: nodes 1..64 (always >=1), edges <=256, ports/node 1..8, total ports <=256, graph outputs 1..16, metadata <=4096 B, params <=4, graph depth <=64, op allowlist per node (one op name), static positive dims.
* Node fields: nonzero unique `node_id`, name, kind, failure policy (inherit/override), aggregation policy (aggregate only), inherited M5 task class/priority 0..31, node deadline offset cap, resource estimate bytes, exact M1 model pin (`model_id`, `model_version`, `variant`, 64-hex `manifest_digest`) for MODEL, allowlisted op + finite params for OP/AGGREGATE, declared typed ports. No payload data in graph descriptors.
* Model nodes: exactly 1 input + 1 output port; M3 runtime resolution pin (`runtime_id/runtime_version/runtime_build/capability_snapshot_key`) comes from verified compile facts and is recorded in the compiled plan; a pipeline reference never means "latest" and no variant/backend substitution occurs.

## Static validation and plan compilation (A02)

* Compiler consumes immutable descriptor + caller-supplied pinned model facts (from M1/M2/M3, with current M3 capability snapshot optional) and compile resource limit; it does **not** load models, open sessions, reserve memory or submit to M5.
* Structural validation: unique nonzero node IDs, unique port IDs per node (across directions), valid directions/dtypes/static dims, node-kind arity/op allowlist/param schemas, edge references/ports, duplicate edge rejection, single DATA edge per input port, condition source INT32 [1], unique condition per target, output references/duplicates, resource sum over limit -> `EF_QUOTA/RESOURCE_OVER_BOUND`.
* Cycle detection runs before any execution with bounded Kahn topo order (deterministic tie-break by node_id ascending) and returns a concrete `cycle_witness` on failure. Depth <=64.
* Model facts: exact match on model/version/variant/manifest_digest; missing/duplicate -> `MODEL_PIN_INVALID`; `trusted=0` -> `EF_UNTRUSTED/MODEL_NOT_TRUSTED`; `compatible=0` -> `EF_NOT_SUPPORTED/MODEL_INCOMPATIBLE`; `stale=1` or current capability snapshot mismatch -> `EF_STALE/MODEL_STALE`.
* Plan is immutable: deterministic topo order, sorted edges, ordered outputs, plan digest = SHA-256 of canonical schema/identity/metadata hash/resource total/topological nodes (pins, runtime snapshot key, op, param hex, ordered input/output port contracts)/edges/outputs. Same inputs => identical digest; changed metadata or capability snapshot key => new plan identity. Invalid graphs never leave a partial plan.

## Execution orchestration through M5 (A03)

* Run preflight validates all graph input bindings (exact port contract, copied borrowed bytes, no missing/unknown/duplicate/connected-port bindings), required session bindings (exact pin match, valid M4 session handle, session input/output contracts match declared model ports); any failure occurs before any scheduler submission.
* Coordinator runs on caller thread; node tasks are submitted through `PipelineScheduler` seam to the global M5 scheduler with node task class/priority, inherited/capped deadline offset, and resource estimate bytes; M6 never manufactures a service estimate (M5 best-effort unknown estimate policy is used; run deadline/cancellation enforced by M6). `max_inflight_nodes` bounds concurrent submissions.
* Dependency/conditional readiness is deterministic; no heavy model work runs on coordinator thread. Ready nodes submit in stable node_id order. Completion processing persists terminal state, publishes typed outputs, releases input consumer refs, unlocks dependents, and records trace events.
* Scheduler rejection (e.g. `EF_QUOTA`) marks node FAILED `scheduler_rejected` and propagates, never hanging. Node completion callbacks carry run/generation-bound handles; stale/duplicate completions are ignored without mutating closed run state.
* Shutdown/terminal states: every node reaches explicit `SUCCEEDED/FAILED/CANCELLED/SKIPPED`; run states `COMPLETED/PARTIAL_SUCCESS/FAILED/CANCELLED/DEADLINE_EXCEEDED/SKIPPED`. Cancellation cancels queued tasks immediately and signals running work cooperatively (unsupported native cancel stays pending until safe boundary, output discarded). Run deadline pre-expired submits no tasks; active deadline cancels and terminates `DEADLINE_EXCEEDED`. Intermediate values released at last consumer boundary; scheduler callback/coordinator cannot touch freed state.

## Typed routing and intermediate ownership (A04)

* Graph values are EdgeFlow-owned buffers with `{dtype, rank, dims, byte_length, contract digest}`; no runtime pointer or native memory crosses an adapter/graph boundary. Routing requires exact destination port type/shape at compile; no implicit conversions (conversion requires an explicit allowlisted op node).
* Fan-out uses consumer reference counts (one ref per consumer DATA/CONDITION edge); value remains valid until all consumers terminal; release is exact-once; double/underflow release rejected. Fan-in aggregation reads inputs in declared port order independent of completion order; missing inputs follow node aggregation policy (skipped tolerated only for `allow_skipped`, failed upstream propagates).
* M3 model outputs remain alive through dependent consumers via EdgeFlow buffers; terminal outputs are retained and transferred to the caller (`ef_buf_t*`) so internal cleanup never frees caller output; taking an output twice cannot duplicate ownership.
* Live intermediate bytes and value count are bounded by run options (defaults 64 MiB / 128, configurable); publication over budget returns `EF_QUOTA` -> node failure (no unbounded accumulation). In-slice ops are `identity` (internal EdgeFlow-owned shared buffer), `scale_bias` (FLOAT32), and `sum` (FLOAT32).

## Conditional branches and failure policies (A05)

* Branch states: selected/ready, not selected (`SKIPPED condition_not_selected`), all outputs skipped (`SKIPPED`), failed, cancelled; downstream of failed/cancelled/selected-skip propagates `SKIPPED upstream_failed/upstream_cancelled/upstream_skipped` unless an AGGREGATE with `allow_skipped` tolerates skipped (never failed) inputs. All-inputs-skipped aggregate is skipped. Empty/missing predicate input or value not in {0,1} => explicit failure (`predicate_type_error`, `EF_INVALID_ARGUMENT`).
* Failure policies: per-node override of graph default:
  * `fail_fast`: node failure cancels active/queued M5 tasks, marks pending nodes `SKIPPED fail_fast`, terminal run `FAILED`.
  * `allow_independent`: independent branches finish; dependents of failed node skip `upstream_failed`; terminal run `FAILED` with no outputs returned.
  * `tolerate`: failed node tolerated; if an independent terminal output succeeded, run is explicit `PARTIAL_SUCCESS` (never `COMPLETED`); if a terminal output is skipped/failed (e.g. merge requires selected failed branch), run is `FAILED` with no output. Partial outputs from failed/cancelled branches never masquerade as complete.
* No automatic retries or silent fallback to a different model variant/identity; each node is submitted at most once. Run deadline/cancellation propagate through M5; kernel interruption is never promised without adapter support.

## Graph conformance, fuzzing and gate (A06)

* Unit suite `tests/unit/test_pipeline.cpp`: schema/compile matrix, deterministic digest + metadata/capability changes, model fact failure modes, cycles with witness, resource over-bound, 500 deterministic fuzzed invalid mutations (all rejected, 0 accepted), router lifetimes/budget, chain/fan-out/merge determinism under reordered completions, conditional true/false/all-skipped/predicate error, fail-fast/allow-independent/tolerate/selected-branch-failure, no-retry check, cancellation (queued/running pending/late duplicate callbacks), pre-expired + active deadline, scheduler rejection, bounded in-flight, deterministic replay trace hash, real M5 worker-thread execution vs coordinator thread, and negative controls `cycle_bypass`, `early_release`, `second_scheduler` detected.
* C11 public ABI conformance `tests/conformance/test_pipeline_abi.c`: compile diagnostics + deterministic plan digest, conditional branch/merge/failure/deadline/binding validation, real TinyCNN model node + scale_bias op executed through M5 workers and M4 session execution (golden parity max abs error 1.1920929e-07; atol 1e-5/rtol 1e-4).
* Gate `scripts/run_m6_pipeline_gate.py` requires 3/3 M6_CASE PASS, 3/3 negative controls DETECTED, fuzz 500/500, full host `ctest` 59/59, inventory 92/92, runtime-neutral headers, privacy scan, clean source revision; evidence `docs/evidence/m6/pipeline-gate.json` + `m6-conformance.log` (IDs/states/reasons/digests only; no raw inputs/outputs or app payloads).
* Matrix rows: host arm64 claims only; physical Android/iOS/emulator/simulator, device performance/deadline/jetsam, cross-class starvation freedom, native cancel interruption, OOM prevention, mobile facade, M7/M8 schemas remain Unverified/not claimed/out of scope. Missing evidence remains Unverified.

## Consequences / risks

* Scope v1 is intentionally narrow (static shapes, single input/output model nodes, three allowlisted ops, INT32 boolean conditions, no retries/streaming/media graphs/arbitrary plugins). Larger graphs/types require schema evolution under a new version, not silent widening.
* Compiler relies on caller-supplied trusted/compatible/not-stale model facts derived from M1/M2/M3; public compile does not resolve trust roots or open sessions. Callers must supply facts from current M3 capability snapshot; mismatch is rejected as stale.
* Strict class precedence inherited from M5 means continuous higher-class load can defer lower-class nodes; within-class aging applies.
* Model output dtype/shape is verified against declared port contract by byte size and session output spec (preflight) at run; M1 record itself does not carry tensor contracts beyond manifest, so node port declarations are validated against the bound M4 session contract.
* Device/mobile and M7/M8 integration remain future work; host-only claims.
* Negative-control harness checks are test-level injections (mutated plans/traces/router event simulations), not production fault-injection switches; no runtime bypass flags exist in public ABI.

## Evidence / references

* ADR-0022 (M5 scheduler), ADR-0021 (M4), ADR-0020 (M3), ADR-0019 (M2), ADR-0018 (M1).
* Tests: `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest`.
* Gate: `python3 scripts/run_m6_pipeline_gate.py`; report/matrix: `docs/m6/pipeline-gate-report.md`, `docs/m6/pipeline-gate-matrix.md`.
* Curriculum: `docs/curriculum/m6/README.md` + A01–A06; milestone `M06-model-call-dag.md`.
