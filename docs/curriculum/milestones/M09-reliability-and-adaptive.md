# M9 — Reliability + Adaptive

**State:** `done` on host/core + additive public C ABI (ADR-0026, 2026-12-22; physical device thermal/pressure validation Unverified)

Failure handling, fallback, circuit breakers, degradation and hysteresis.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Failure Taxonomy |  | proposed |
| W2 | Retry and Recovery |  | proposed |
| W3 | Circuit Breakers |  | proposed |
| W4 | Degradation Policies |  | proposed |
| W5 | Adaptive Execution |  | proposed |

## What this milestone must contain

- Every error code has exactly one retryability verdict
- A failing backend trips a breaker and recovers with hysteresis, not flapping
- Degradation is a declared ladder (variant → cheaper variant → reduced rate)

## Exit criteria

- No retry storm: attempts are bounded and jittered
- Breaker state transitions are observable and tested
- Degraded results are marked as degraded

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-22)

* Public header `core/include/edgeflow/ef_reliability.h` (12 additive exports; total 133); internal `core/src/reliability/reliability.{h,cpp}`; public wrappers `core/src/api/c_api_reliability.cpp`.
* ADR-0026; curriculum `docs/curriculum/m9/` A01–A05; gate report/matrix `docs/m9/`; tests `EdgeFlowReliabilityUnitTest`, `EdgeFlowReliabilityAbiTest`; gate `scripts/run_m9_reliability_gate.py`; evidence `docs/evidence/m9/`; host `ctest` 65/65; ABI 133/133.
* Explicit scope notes: host arm64 fixture signals only; physical device thermal/pressure/threshold/performance rows Unverified; adaptive controller proposal-only (owner applies at safe boundary); breaker/adaptive state in-memory per handle; in-process crash recovery, M10 streaming, M14 facade, real providers out of scope.
