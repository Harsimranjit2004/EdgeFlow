# M8 — Contracts + Predictor

**State:** `done` on host/core + additive public C ABI (ADR-0025, 2026-12-22; physical Android/iOS contract/predictor lanes Unverified)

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

## Implemented package (2026-12-22)

* Public header: `core/include/edgeflow/ef_contract.h` (20 additive exports; total 121); internal engine `core/src/contract/{contract_engine.h,contract_engine.cpp,predictor_registry.h,predictor_registry.cpp}`; public wrappers `core/src/api/{c_api_contract.cpp,c_api_contract_predictor.cpp}`.
* Decision record: `docs/decisions/ADR-0025-m8-contracts-predictor.md` (closed contract schema v1, four-layer validation, allowlisted conversion op with copy/resource accounting, exact predictor resolution + resolution digest, M0 factory via M3, no fallback/latest retargeting).
* Assignment docs: [docs/curriculum/m8/README.md](../m8/README.md) (A01–A05).
* Tests/gate: `EdgeFlowContractUnitTest`, `EdgeFlowContractAbiTest` (3 C11 cases incl real TinyCNN trusted import/resolution/factory parity 2.23517418e-08), `scripts/run_m8_contract_gate.py`; full host `ctest` 63/63; evidence `docs/evidence/m8/`.
* Gate report/matrix: `docs/m8/contract-gate-report.md`, `docs/m8/contract-gate-matrix.md`.
* Explicit scope notes: host arm64 Debug + tinycnn only; device/emulator/Release/sanitizer/large-model rows Unverified; provider metadata abstraction only (no camera/file/network implementations); public allowlist compiled-in (internal custom seam test-only, unapproved not selectable); bounded dynamic shapes runtime-revalidated against downstream contracts (no relational shape equality); M14 facade/npm SDK and domain media/tokenizer contract frameworks out of scope.
