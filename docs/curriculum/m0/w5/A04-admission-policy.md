# W5 A04 — Admission Policy and Rejection Reasons

**State:** `done`

Decide whether a request may start: explicit predicates in a documented order, actionable reasons,
and eviction recommendations instead of in-lock cleanup.

## Predicate order (ADR-0009 D11)

| # | Predicate | Rejection reason | Token created |
|---|---|---|---|
| 1 | invalid request (empty owner, zero bytes) | `InvalidRequest` | no |
| 2 | request > effective budget | `Oversize` | no |
| 3 | trustworthy deadline `Infeasible` (W6 input; `Unknown` ignored) | `DeadlineInfeasible` | no |
| 4 | class cap (`set_class_cap`) exceeded | `ClassCapExceeded` | no |
| 5 | fits `committed + pending + bytes <= effective` | `Admitted` | **yes**, atomically |
| 6 | safe evictable resources can cover the gap | `NeedsEviction` + recommendations | no |
| 7 | no evictable resources, or not enough | `Rejected` `BudgetExhausted` / `BudgetExhaustedNonEvictable` | no |

`AdmissionDecision` carries outcome, reason, detail, token id, requested/effective/committed/pending
bytes and recommendations; `describe()` renders it deterministically. A failed or needs-eviction
decision never creates a token and never frees anything inside the lock — the caller evicts outside and
retries against a fresh snapshot.

Worked example: effective 100, committed 55, pending 20, request 30 → `NeedsEviction` recommending the
safe 55-byte buffer; retry without a release stays `NeedsEviction`; after the owner releases, retry is
`Admitted` (pending 50).

## Acceptance criteria

- [x] Admitted carries token + pre-decision snapshot counters
- [x] Invalid request, oversize, deadline infeasible, class cap each rejected with detail and no token
- [x] `Unknown` deadline feasibility ignored; `Feasible` admits
- [x] Eviction flow: recommendation, no in-lock release, stale retry cannot admit, admit after release
- [x] Pinned-only → `BudgetExhaustedNonEvictable` with empty recommendations
- [x] Insufficient evictable → `BudgetExhausted` with the safe candidates listed

## Evidence

`EdgeFlowResourceGovernorTest` (admission cases):
`Resource governor test passed: reservations, growth, token RAII, admission predicates, eviction ordering, safe release`

**Next:** A05 — Eviction Recommendations and Safe Release
