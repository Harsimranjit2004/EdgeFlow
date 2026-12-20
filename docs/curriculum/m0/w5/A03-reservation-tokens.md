# W5 A03 — Reservation Lifecycle and Tokens

**State:** `done`

Reserve capacity before growth, then commit, grow, or release exactly once with a move-only token
owned by the requesting session.

## Lifecycle (ADR-0009 D10)

| Verb | Behaviour |
|---|---|
| `reserve(request)` | atomic with the budget check under the governor mutex: `committed + pending + bytes <= effective` and class cap; returns a token id; empty owner / zero bytes rejected |
| `outstanding_reservations()` | debug accounting: every live token with owner, class, category, amount |
| `commit_reservation(id, actual)` | pending → ledger entry `token-<id>`; `actual > reserved` refused (`request a growth reservation`); `actual < reserved` returns the unused capacity |
| `grow_reservation(id, new_amount)` | must exceed the current amount and fit the remaining budget/class cap; failure leaves the old amount |
| `release_reservation(id)` | cancels a pending reservation; duplicate/unknown → `reservation: unknown token` |
| `ReservationToken` | non-copyable, movable handle; `commit(actual)` / `release()`; destructor releases if still live (RAII), so a forgotten token cannot leak accounting |

Worked example: budget 100, committed 60, pending 20 → request 25 rejected (`60 + 20 + 25 > 100`);
release the 20 → request 25 admitted (pending 25, committed 60).

## Acceptance criteria

- [x] Reserve/release balance with committed bytes; overcommit rejected
- [x] Commit with actual ≤ reserved; actual > reserved refused; committed resource released once
- [x] Growth beyond estimate requires explicit growth; capacity/class cap checked; failed growth keeps state
- [x] Duplicate release and unknown token rejected
- [x] Token move-only; move-from empty; destructor releases committed or pending exactly once
- [x] Outstanding-token report lists owners and amounts

## Evidence

`EdgeFlowResourceGovernorTest` (reservation, commit/growth and token RAII cases):
`Resource governor test passed: reservations, growth, token RAII, admission predicates, eviction ordering, safe release`

**Next:** A04 — Admission Policy and Rejection Reasons
