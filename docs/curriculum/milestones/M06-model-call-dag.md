# M6 — Model-call DAG

**State:** `planned`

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
