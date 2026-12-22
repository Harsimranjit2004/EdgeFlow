# M6 Model-Call DAG Release Gate Report

**Gate:** M6 — Model-Call DAG (host/core + additive public C ABI slice)
**Policy / decision:** ADR-0023 · **Evidence:** `docs/evidence/m6/pipeline-gate.json`, `docs/evidence/m6/m6-conformance.log`
**Matrix:** `docs/m6/pipeline-gate-matrix.md` · **Owner / reviewer:** Harsimranjit Singh (repository owner)
**Date:** 2026-12-22 · **Branch:** `main` (merged from `m6-model-call-dag`)

## 1. Outcome

**Host arm64 gate: PASS** for the implemented M6 scope. Required C11
conformance cases **3 / 3 PASS**; required negative controls **3 / 3 DETECTED**
(`cycle_bypass`, `early_release`, `second_scheduler`); fuzz cases **500 / 500
rejected** (0 accepted); unit suite pass (`EdgeFlowPipelineUnitTest`, deterministic
replay trace SHA-256 + plan/model/output digests); full host `ctest` **59 / 59**;
public ABI inventory **92 / 92** (M0 21 + M1 26 + M2 10 + M3 6 + M4 16 + M5 9 +
M6 4 additive functions); public headers runtime-neutral; log privacy scan
pass. **Unverified:** physical Android/iOS/emulator/simulator graph execution,
device performance/deadline precision/jetsam, cross-class starvation freedom,
OOM prevention, native in-flight kernel interruption, M7 trace schema/M8
contracts, mobile facade.

## 2. Evaluated tuple

| Item | Value |
|---|---|
| Source revision | `source_revision.commit` in `docs/evidence/m6/pipeline-gate.json` (`dirty` false required) |
| Platform | macOS arm64 host only |
| Public ABI | ABI v1 additive; 4 `ef_pipeline_*` exports; total inventory 92; no existing symbol/signature/struct changed |
| Schema / boundary | ADR-0023: bounded model-call DAG only; schema v1; nodes 1..64, edges <=256, ports/node 1..8, total ports <=256, outputs 1..16, metadata <=4096 B, depth <=64, static shapes only |
| Node allowlist | MODEL (exact M1 model/version/variant/digest + M3 runtime/snapshot pin from verified facts), OP `identity`/`scale_bias`, AGGREGATE `sum` (`require_all`/`allow_skipped`) |
| Policy | M5 policy v1 via one global M5 scheduler; M6 best-effort unknown estimate (never manufactured); bounded in-flight nodes; no graph threads/worker pools |
| Runtime / model | ExecuTorch 1.5.0+985c1cec host Debug via M4 sessions; tinycnn.pte v1 fixture (26,024 B) |
| Golden parity | TinyCNN model node + scale_bias op (`x*2+1`) max abs error **1.1920929e-07** (atol 1e-5 / rtol 1e-4) |
| Digests / hashes | `metrics` (`plan_digest`, `tinycnn_graph_plan_digest`, `replay_trace_sha256`, `graph_digest`, `chain_output_sha256`, `fanout_merge_output_digest`, `parity_max_abs_error`) and `artifacts` map in `docs/evidence/m6/pipeline-gate.json` |
| Accounting | M4 manager budget 100000/safety 10000; scheduling estimates only |

## 3. Matrix summary

All executed rows Pass on host arm64; target/device/out-of-scope rows remain
Unverified/not claimed — see `docs/m6/pipeline-gate-matrix.md`.

## 4. Permitted product statements (bounded)

* On host arm64, EdgeFlow M6 schema v1 accepts only bounded typed model-call
  DAGs of pinned MODEL nodes, allowlisted pure ops and deterministic
  aggregation; invalid, cyclic, oversized, ill-typed, untrusted/stale model
  graphs and 500 fuzzed malformed mutations are rejected before execution.
* Compilation is side-effect free and deterministic: topological plan and
  plan digest are stable for identical descriptor/facts; changed metadata or
  capability snapshot key yields a new plan identity.
* Execution submits every node task through the single M5 scheduler seam on
  the caller coordinator thread with no graph threads; bounded in-flight;
  stale/duplicate completion callbacks ignored; cancellation/deadline reach
  queued and active nodes with explicit terminal states; native kernel
  interruption is not claimed.
* Typed routing uses EdgeFlow-owned buffers with consumer refcounts, exact-once
  release, bounded live intermediates, deterministic declared-order merges and
  terminal outputs retained for the caller until release; no runtime pointer
  escapes.
* Conditional branches use INT32 [1] 0/1 metadata; failure policies
  fail-fast/allow-independent/tolerate are explicit with no automatic retries;
  PARTIAL_SUCCESS is distinct from full success; selected-branch failure never
  yields empty partial success.
* A real TinyCNN model node executed through M5 workers and M4 session
  execution with golden-scaled parity (1.1920929e-07).

Statements **not** permitted: "verified on Android/iOS/emulators", "general
graph/media platform", "streaming/Airflow-like engine", "arbitrary code/plugin
safe", "OOM prevention or exact memory guarantees", "kernel interruption on
in-flight cancel", "cross-class starvation free", "M7/M8 contracts done",
"multi-artifact/dynamic-shape support".

## 5. Remaining risks / follow-ups

1. **Device evidence Unverified** — no Android/iOS/emulator/simulator graph
   execution or performance/deadline/jetsam measurements in this slice.
2. **Narrow schema v1** — static shapes only; model nodes single input/output;
   allowlist only `identity`/`scale_bias`/`sum`; INT32 [1] boolean conditions;
   no retries, streaming, media graph, arbitrary plugins/dynamic operations,
   multi-artifact model nodes. Wider types require schema evolution.
3. **Model contract derivation** — M1 record carries manifest identity; node
   tensor contracts are declared by descriptor and validated against bound M4
   session input/output contracts at run preflight. Caller must supply trusted,
   compatible, current capability model facts to compile.
4. **Scheduler policy bound inherited** — strict class precedence means
   continuous higher-class load may defer lower-class nodes; aging applies
   within class only.
5. **In-flight cancellation** — ExecuTorch adapter reports no cooperative
   cancel; cancelled running node tasks remain pending until safe boundary and
   lose output. No kernel interruption claim.
6. **Registry/facade gaps** — M6 plan digest/compiled plan is not persisted
   across processes; mobile facades do not expose pipeline ABI; M8 full
   predictor/contract registry and M7 full trace/metrics schema remain future
   milestones.
7. **Negative controls are test-level** — mutated plan/trace/router event
   checks prove detection; no fault-injection bypass flags exist in production
   ABI.
