# M8 — Contracts + Predictor

**State:** `planned`

Typed contracts, named predictor registry and request assembly.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Typed Model Contracts |  | proposed |
| W2 | Tensor and Data Validation |  | proposed |
| W3 | Predictor Registry |  | proposed |
| W4 | Predictor Factory |  | proposed |
| W5 | Request and Result Assembly |  | proposed |

## What this milestone must contain

- A contract is validated once at warm and reported as a schema view
- Named predictors are resolvable by id with an explicit version policy
- Missing features follow the declared policy (`fail` or `default`), never silently

## Exit criteria

- Dtype/rank/dim mismatch produces a specific `INPUT_*` code
- `warm()` is idempotent and never downloads
- `artifactVersion` is present on every result

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
