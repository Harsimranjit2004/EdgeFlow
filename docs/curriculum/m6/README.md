# M6 — Model-Call DAG (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0023; physical
Android/iOS graph execution **Unverified** — host arm64 only). **Branch:**
merged to `main` (formerly `m6-model-call-dag`).

M6 is a narrow, bounded, versioned model-call DAG over M1 pinned model
identities, M3 runtime resolution, M4 sessions/leases and the single M5
scheduler. It creates no worker pool and accepts no arbitrary executable code.

| Assignment | Page | Result |
|---|---|---|
| A01 Pipeline Boundary and Typed Graph Schema | [A01](A01-pipeline-boundary-schema.md) | ADR-0023 boundary, schema v1, limits, node kinds/allowlist, exact pins |
| A02 Static Validation and Plan Compilation | [A02](A02-static-validation-plan.md) | Structural/type/cycle/condition checks, model fact gates, immutable digest |
| A03 Execution Orchestration Through M5 | [A03](A03-execution-through-m5.md) | Dependency readiness, M5 task submission, bounded in-flight, deadline/cancel |
| A04 Typed Routing and Intermediate Ownership | [A04](A04-typed-routing-ownership.md) | Refcounted fan-out, deterministic fan-in, bounded values, terminal ownership |
| A05 Conditional Branches and Failure Policies | [A05](A05-branches-failure-policies.md) | INT32 0/1 conditions, skip/merge, fail-fast/allow-independent/tolerate, no retries |
| A06 Graph Conformance, Fuzzing and Gate | [A06](A06-conformance-fuzz-gate.md) | 500 fuzzed rejects, replay trace, negative controls, real TinyCNN through M5/M4 |

Additive public ABI: `core/include/edgeflow/ef_pipeline.h` (4 exports;
inventory 92). `ctest` 59/59. Evidence: `docs/evidence/m6/`; report/matrix:
`docs/m6/`. Accounting bytes remain estimates; device/mobile rows Unverified;
M7 trace schema and M8 type contracts remain extension points only.
