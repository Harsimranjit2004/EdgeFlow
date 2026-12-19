# M1 — Model Lifecycle

**State:** `planned`

Model manifests, registry, artifacts, installation, versioning and rollback.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Model Identity and Manifests |  | proposed |
| W2 | Model Registry |  | proposed |
| W3 | Artifact Storage |  | proposed |
| W4 | Installation and Versioning |  | proposed |
| W5 | Model Updates and Rollback |  | proposed |

## What this milestone must contain

- A model identity is a stable `model_id` plus a monotonically increasing artifact version
- Install is asynchronous, atomic, and leaves no staging directory on failure
- Activation is a scope-level pointer swap that never invalidates in-flight runs

## Exit criteria

- `ef_catalog_install` / `ef_catalog_activate` / `ef_catalog_state` exist and are versioned
- A killed install leaves the previous version active and usable
- Rollback to a pinned version is a single call and is observable in stats

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
