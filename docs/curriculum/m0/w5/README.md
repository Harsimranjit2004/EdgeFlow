# W5 — Resource Admission Policy

**State:** `done` · **Milestone:** M0 · **Assignments:** A01–A06

W4 decides whether a runtime/model/device combination is compatible. W5 answers the next question:
**can this request safely start now within the accounted memory envelope?** One governor owns the
ledger, the budget and the reservations; it reserves before growth, never evicts pinned or in-flight
resources, returns reasons, and recommends evictions that the owning component executes outside the
lock. Accounting is an **envelope**, not a cap on process RSS. The public C ABI is unchanged.

> Provenance: the six assignments are this repository's proposed sequencing of the workshop; W5 is not
> an upstream canonical catalogue. Contract: ADR-0009 (A01–A06).

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Resource Categories and Accounting](A01-resource-accounting.md) | Categories, tri-state amounts, shared-weight dedupe, ledger invariants | `done` |
| A02 | [Effective Budget and Safety Headroom](A02-budget-and-headroom.md) | `min(configured, advisory − reserve, profile)`, provenance, monotone pressure | `done` |
| A03 | [Reservation Lifecycle and Tokens](A03-reservation-tokens.md) | Atomic reserve, commit, growth, release once, move-only RAII token | `done` |
| A04 | [Admission Policy and Rejection Reasons](A04-admission-policy.md) | Predicate order, reasons, recommendations without in-lock cleanup | `done` |
| A05 | [Eviction Recommendations and Safe Release](A05-eviction-recommendations.md) | Unpinned → LRU → size; pinned never listed; ledger follows confirmed release | `done` |
| A06 | [Admission Conformance, Concurrency and Pressure](A06-conformance-and-pressure.md) | Contention, churn, pressure monotonicity, pinned exclusion, TSan | `done` |

## Files

| Path | Role |
|---|---|
| `core/src/resource/accounting.h/.cpp` | A01: `ResourceCategory`, `Amount`, `ResourceEntry`, `ResourceLedger`, `AccountingSnapshot`, `describe` |
| `core/src/resource/budget.h/.cpp` | A02: `BudgetInputs`, `BudgetSnapshot`, `compute_budget`, `tighten_for_pressure` |
| `core/src/resource/eviction.h/.cpp` | A05: `EvictionCandidate`, `EvictionRecommendation`, pure `recommend_eviction` |
| `core/src/resource/governor.h/.cpp` | A03/A04/A05: `ResourceGovernor`, `ReservationToken`, `AdmissionDecision`, `describe` |
| `tests/unit/test_resource_accounting.cpp` | `EdgeFlowResourceAccountingTest` |
| `tests/unit/test_resource_budget.cpp` | `EdgeFlowResourceBudgetTest` |
| `tests/unit/test_resource_governor.cpp` | `EdgeFlowResourceGovernorTest` |
| `tests/unit/test_resource_concurrency.cpp` | `EdgeFlowResourceConcurrencyTest` |
| `docs/decisions/ADR-0009-resource-governor.md` | the frozen contract |

## Evidence

- `ctest --test-dir build` → **39 / 39** (4 native + 35 EdgeFlow)
- `ctest -R EdgeFlow` → **35 / 35** in `build`, `build-release`, `build-sanitize`, `build-tsan`
- `EdgeFlowResourceAccountingTest`: `categories, tri-state amounts, shared-weight dedupe, exactly-once release, snapshots`
- `EdgeFlowResourceBudgetTest`: `formula worked example, provenance, missing signals, invalid reserve, monotone pressure`
- `EdgeFlowResourceGovernorTest`: `reservations, growth, token RAII, admission predicates, eviction ordering, safe release`
- `EdgeFlowResourceConcurrencyTest`: `contention, release/reacquire, churn, pressure monotonicity, pinned exclusion` (TSan lane green)
- `libedgeflow.dylib`: **21** `_ef_*` exports, **0** ExecuTorch symbols; `core/include/edgeflow/` unchanged

## Exit criteria

- [x] Every category has owner, unit, source of size and release event
- [x] Budget formula and headroom inputs have provenance; unknown/estimated resources are not zero
- [x] Reservation state and exactly-once release enforced; concurrent requests cannot overcommit
- [x] Admission returns reasons; eviction is advisory, never in-lock cleanup
- [x] Pinned/active resources are never evicted
- [x] 100-unit hand-checkable fixtures plus concurrency and pressure cases
- [x] RSS limitations and unverified device-pressure facts reported
