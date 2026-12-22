# M6-A01 — Pipeline Boundary and Typed Graph Schema

**Status:** done (host/core; ADR-0023) · **Tests:** `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest`

## Implemented
- Pipeline-boundary ADR-0023 accepted: model-call DAG only; not a general media graph, Airflow-style engine, streaming graph, arbitrary code manifest or full M8 registry. Pipeline record separate from M1 model record and M4 predictor/session instance.
- Additive public ABI `ef_pipeline.h` (4 exports; inventory 92): `ef_pipeline_compile`, `ef_pipeline_plan_digest`, `ef_pipeline_plan_destroy`, `ef_pipeline_run`. Versioned structs (`EF_PIPELINE_SCHEMA_VERSION=1`, descriptor/node/port/edge/output/fact/inputs/diagnostic/run-options/result/node-status).
- Bounded schema: nodes 1..64, edges <=256, ports/node 1..8, total ports <=256, outputs 1..16, metadata <=4096 B, params <=4, depth <=64, static positive dims. Unknown schema version, flags and critical malformed fields rejected.
- Node kinds narrowly: MODEL (one input/output port; exact M1 `model_id`, `model_version`, `variant`, 64-hex `manifest_digest`; runtime resolution/snapshot key carried from verified facts), OP allowlist `identity` / `scale_bias` (finite params), AGGREGATE allowlist `sum` with declared `require_all`/`allow_skipped` policy. Arbitrary operation names are rejected.
- Node IDs nonzero unique, typed ports with dtype/rank/static dims, dependency edges DATA/CONDITION, conditions limited to INT32 rank-1 shape [1] 0/1 metadata, failure policy per node/override graph default, inherited M5 task class/priority 0..31, deadline offset cap, resource estimate bytes, graph outputs. No payload data in descriptors.
- Schema evolution: versioned header/schema; future M8 type contracts are an extension point only (not implemented); M7 full trace schema remains M7 work.

## Evidence / acceptance
- Unit + C11: valid graph compiles; duplicate IDs/ports/edges, missing refs/ports, type/shape mismatch, unknown node kind/op, bad condition source, invalid outputs, oversized metadata, cycle with witness, resource over-bound; model pin exactness and no "latest" resolution; zero compile-time model/session/scheduler side effects.
