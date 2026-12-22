# M6-A02 — Static Validation and Plan Compilation

**Status:** done (host/core; ADR-0023) · **Tests:** `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest`

## Implemented
- `compile_pipeline` / `ef_pipeline_compile` consume immutable descriptor + caller-supplied pinned model facts + optional current M3 capability snapshot + resource limit; no model loading, session acquire, reservation, or M5 submission.
- Structural checks: unique node/port IDs, edge refs/ports, duplicate edges, single DATA edge per input, condition-source dtype/shape, one condition per target per TRUE/FALSE, output refs/duplicates, node kind/op arity/param schemas, positive static dims, total resource estimate vs limit (`EF_QUOTA/RESOURCE_OVER_BOUND`), depth bound.
- Cycle detection before execution via deterministic Kahn topological order (node_id ascending tie-break); residual cycle produces concrete `cycle_witness` (`a->b->a` / self-cycle). No partial executable plan on failure.
- Model pins matched exactly on model/version/variant/manifest digest against facts; missing/duplicate fact -> `MODEL_PIN_INVALID`; `trusted=0` -> `EF_UNTRUSTED/MODEL_NOT_TRUSTED`; `compatible=0` -> `EF_NOT_SUPPORTED/MODEL_INCOMPATIBLE`; `stale=1` or current capability snapshot mismatch -> `EF_STALE/MODEL_STALE`. Plan records fact runtime id/version/build/snapshot key.
- Immutable plan: topological node order, canonical sorted edges, ordered outputs; plan digest = SHA-256 of canonical graph identity, metadata hash, resource total, topological nodes (model pin + runtime snapshot key, op/params, port contracts), edges, outputs. Identical inputs yield identical digest; changed metadata/capability snapshot yields new plan identity.
- Diagnostics: structured status/code/node_id/message/cycle_witness (`ef_pipeline_diagnostic_t`); C ABI and internal compile both expose codes.

## Evidence / acceptance
- Unit: valid chain compile, identical recompile digest, metadata change digest, capability snapshot change digest; schema/kind/op/model/trust/compat/stale/resource/dup/ref/type/shape/condition/cycle diagnostics; 500 deterministic fuzzed invalid descriptors all rejected (0 accepted) before any execution.
- C11: compile + repeated digest equality; schema 2, cycle witness, duplicate node, shell_exec op, type mismatch, untrusted/incompatible/stale/missing model facts, resource over-bound; zero scheduler submissions during compile.
