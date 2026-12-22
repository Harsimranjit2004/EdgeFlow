# M1 — Model Lifecycle

**State:** `done` — core + public C ABI implemented and tested (ADR-0018; 2026-12-21)

Model manifests, registry, artifacts, installation, versioning and rollback.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Model Identity and Manifests | A01 | done |
| W2 | Model Registry | A02 | done |
| W3 | Artifact Storage | A03, A04, A07 | done |
| W4 | Installation and Versioning | A04, A05 | done |
| W5 | Model Updates and Rollback | A05–A08 | done |

## What this milestone must contain

- A model identity is a stable `model_id` plus a monotonically increasing artifact version
- Install is asynchronous, atomic, and leaves no staging directory on failure
- Activation is a scope-level pointer swap that never invalidates in-flight runs

## Exit criteria

- Versioned public model-management C ABI exists (`ef_model_*`, 26 additive symbols, ADR-0018;
  the illustrative `ef_catalog_*` names in the draft were not adopted)
- A killed install leaves the previous version active and usable
- Rollback to a pinned version is a single call and is observable in stats

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-21)

* Public header: `core/include/edgeflow/ef_model.h`; core: `core/src/model/`;
  API wrappers: `core/src/api/c_api_model.cpp`.
* Decision record: `docs/decisions/ADR-0018-model-management-m1.md`.
* Assignment docs: [docs/curriculum/m1/README.md](../m1/README.md) (A01–A08).
* Tests: `EdgeFlowModelLifecycleTest` (unit) + `EdgeFlowModelAbiTest` (C11 conformance);
  full host suite `ctest` 48/48; evidence `docs/evidence/m1/model-lifecycle.log`.
* Explicit scope notes: publisher signatures/SEC01/SEC02 out of M1; multi-artifact install
  unsupported in this slice (`EF_NOT_SUPPORTED`); JS/TS/Kotlin/Swift facade exposure deferred
  (facades stay on the frozen 21-function M0 boundary).
