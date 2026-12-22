# M6 — Model-call DAG

**State:** `done` on host/core + additive public C ABI (ADR-0023, 2026-12-22; physical Android/iOS graph behavior Unverified)

Graph registry, typed graph, validation, planning and execution.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Graph Fundamentals |  | proposed |
| W2 | DAG Representation |  | proposed |
| W3 | Graph Validation |  | proposed |
| W4 | Execution Planning |  | proposed |
| W5 | Parallel Execution |  | proposed |
| W6 | Branching, Joins and Failure Policies |  | proposed |

## What this milestone must contain

- A graph is data (`ef_graph_desc`), compiled once, executed many times
- Cycles, unknown ops and arity mismatch are rejected at compile
- Failure policy is per node: fail, skip, or substitute

## Exit criteria

- `ef_pipeline_compile` rejects every invalid graph in the fixture set
- Independent branches execute in parallel within the worker budget
- A node failure produces a typed partial result, never a partial write

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-22)

* Public header: `core/include/edgeflow/ef_pipeline.h` (4 additive exports; total 92); internal pipeline core in `core/src/pipeline/{pipeline_internal.h,pipeline_compiler.cpp,pipeline_router.cpp,pipeline_executor.cpp}`; public wrappers `core/src/api/c_api_pipeline.cpp`.
* Decision record: `docs/decisions/ADR-0023-m6-model-call-dag.md` (pipeline boundary: narrow bounded model-call DAG; no general media graph/Airflow/streaming/arbitrary code/full M8 registry).
* Assignment docs: [docs/curriculum/m6/README.md](../m6/README.md) (A01–A06).
* Tests/gate: `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest` (3 C11 cases; 500 fuzzed invalid graphs; 3 negative controls), `scripts/run_m6_pipeline_gate.py`; full host `ctest` 59/59; evidence `docs/evidence/m6/`.
* Gate report/matrix: `docs/m6/pipeline-gate-report.md`, `docs/m6/pipeline-gate-matrix.md`.
* Explicit scope notes: host arm64 only; mobile/emulator/Release/sanitizer graph execution Unverified; schema v1 static shapes/single-port model nodes/3 allowlisted ops/INT32 [1] conditions; no retries/streaming/arbitrary plugins; accounting estimates only; native in-flight cancel unsupported; M7 trace schema/M8 contracts/mobile facade out of scope.
