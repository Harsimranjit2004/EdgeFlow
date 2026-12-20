# ADR-0009 — Resource governor: accounting, budget, reservations, admission and eviction (W5-A01…A06)

**Status:** accepted · **Date:** 2026-12-20 · **Scope:** M0 / W5 — Resource Admission Policy
**Assignments:** W5-A01 Accounting · A02 Budget & headroom · A03 Reservation tokens · A04 Admission ·
A05 Eviction recommendations · A06 Conformance, concurrency & pressure

## Context

W3 owns fixed arenas per predictor (4 MiB method, 1 MiB temp, metadata-sized planned buffers) and W4
decides compatibility from capability evidence. Nothing in the repo accounts for memory across
sessions, reserves capacity before growth, or protects pinned/in-flight resources. `core/src/resource/`
does not exist and `EngineConfig` (`core/src/engine/engine_config.h`) has only `max_sessions`,
`storage_root`, `flags` — **no memory budget field**.

This ADR freezes the resource governor contract before any code. The governor is an internal
`edgeflow::resource` component in `core/src/resource/`; it changes no public header, adds no exported
symbol and no new `ef_status_t`. It is an **accounting envelope**, never a hard cap on process RSS:
external app memory, drivers, frameworks, fragmentation and runtime scratch are unobservable.

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | Internal C++17 value types + one `ResourceGovernor` in `core/src/resource/`; `core/include/edgeflow/`, `ExecutionInterface`, `Engine`, `Predictor`, `ef_*` (21 exports) and `ef_status_t` stay unchanged | The public ABI is frozen (ADR-0004) |
| D2 | M0 budget is configured through an internal `BudgetInputs` record, not through `ef_engine_config_t` (adding a field would be an additive ABI change and is out of W5) | Keep W5 side-effect-free on the ABI; engine wiring is a later additive change |
| D3 | **Amounts are tri-state like W4 evidence:** `Amount{kind: Exact|Estimated|Unknown, bytes}`. `Unknown` must carry a conservative byte bound (0 rejected as invalid); totals are reported per kind and never merge kinds silently. Unknown is never treated as zero | Conservative accounting; the same "unknown is not free" rule as ADR-0006 |
| D4 | **Categories (A01):** `SharedWeights`, `SessionPrivateState`, `RuntimeOverhead`, `WorkingSetReservation`, `EdgeflowBuffer`, `Unobservable`. Each `ResourceEntry` carries `id`, `identity`, category, `Amount`, `sharing_key`, `pinned`, `last_used_tick`, `owner` | Every category has an owner, unit (bytes), source of size and release event |
| D5 | **Shared-weight dedupe:** a `SharedWeights` entry with a non-empty `sharing_key` is counted once per key (reference counted across registrations); the bytes stay counted until the last registration of that key is released. A `SharedWeights` entry **without** a sharing key is counted per registration (conservative — no assumed sharing) | Same artifact identity counted once; missing identity never assumed shared |
| D6 | Ledger operations are `register_resource(entry)` / `release_resource(id)`; duplicate id, unknown id or second release return `"<field>: <reason>"` and change nothing (exactly-once release); `AccountingSnapshot` reports per-category exact/estimated/unknown totals, `committed`, `pending`, `unknown_bytes`, `active_resources` | Deterministic, no exceptions, release once |
| D7 | **One decision authority:** `ResourceGovernor` owns the ledger, the budget and the pending reservations under one mutex. Everything else reports events or requests capacity; nothing else decides the budget | C10 single authority; concurrent admission cannot double-spend |
| D8 | **Budget (A02):** `BudgetInputs{configured, profile, advisory, safety_reserve}` with `BudgetSignal{available, bytes, source}` provenance per signal. Effective accounting budget = `min` of the available terms among `configured`, `advisory - safety_reserve`, `profile`; no available signal → error (never unlimited, never zero); `available` bytes must be > 0; `safety_reserve > advisory` → error (underflow rejected). Snapshot records `effective`, inputs, and `formula` text. With no advisory signal the reserve is not subtracted — the configured/profile cap is assumed to already include headroom (documented) | Explicit arithmetic and provenance; missing signals cannot widen the budget |
| D9 | **Pressure (A02/A06):** `tighten_for_pressure(snapshot, percent_reduction)` (0–100) returns a snapshot whose effective budget is never larger than the input (`effective - effective*percent/100`); invalid percent → error. Applying pressure to a live governor requires the new effective to be ≤ current effective and never releases existing accounting — it only tightens future admission | Monotone non-increasing under worsening pressure; no silent eviction |
| D10 | **Reservations (A03):** `reserve(request) -> ReservationResult{ok, error, token_id, bytes}` is atomic with the budget check (`committed + pending + bytes <= effective`, plus class cap). Pending reservations are tracked with owner, class, category, amount; `commit_reservation(id, actual)` converts pending → ledger entry (actual > reserved is refused: request `grow_reservation(id, new_amount)` first; actual < reserved commits the actual amount); `release_reservation(id)` returns pending capacity exactly once; duplicate/unknown release returns an error. `outstanding_reservations()` lists every token for debug accounting; a `ReservationToken` is a move-only handle (non-copyable, so release rights cannot be duplicated) | Reserve before growth; no lost token; exactly-once release |
| D11 | **Admission (A04):** `admit(AdmissionRequest{reservation, deadline}) -> AdmissionDecision{outcome, reason, detail, token_id, requested/effective/committed/pending bytes, recommendations}`. Predicate order: (1) invalid request (empty owner, zero/unknown-zero amount) → `InvalidRequest`; (2) oversize (bytes > effective) → `Oversize`; (3) deadline feasibility: only a trustworthy `Infeasible` rejects (`DeadlineInfeasible`); `Unknown`/absent is ignored because scheduling is W6's responsibility; (4) class cap (`set_class_cap(class, bytes)`) exceeded → `ClassCapExceeded`; (5) fits → `Admitted` with a reservation token created atomically; (6) else eviction scan: if safe candidates can free enough → `NeedsEviction` with ordered recommendations and **no token**; (7) if even all evictable resources are insufficient → `Rejected` `BudgetExhaustedNonEvictable` (or `BudgetExhausted` with recommendations). A rejected/needs-eviction decision never creates a token | Deterministic rule order, first failing predicate named, never frees inside the lock |
| D12 | **Eviction (A05):** only `pinned == false` entries are candidates (pinned = active lease / in-flight buffer; owners change pin state via `set_pinned`). Order: LRU first (`last_used_tick` ascending — monotonic logical tick, no wall clock), then size descending, then id ascending. `recommend_eviction(need_bytes)` and admission return advisory lists; the owning component closes/releases outside the governor lock and reports the actual release; accounting decreases only on confirmed `release_resource`. A candidate that becomes pinned after recommendation is revalidated by the owner and skipped; the governor recomputes on the next call | Recommendation ≠ destruction; ledger follows observed release |
| D13 | **Conformance (A06):** hand-checkable 100-unit fixtures plus byte-scale ones; 20 concurrent reservations of 10 against budget 100 admit exactly 10; committed+pending ≤ effective at every observable snapshot; pressure step-down monotone; pinned resources never recommended; duplicate shared weights counted once; unknown accelerator memory counted, not zero; TSan lane covers the concurrency test. Host synthetic tests only — **no physical-device pressure validation is claimed** | Prove invariants, not device behavior |

## Accounting envelope vs RSS

`AccountingSnapshot.committed` / `pending` / `effective` are EdgeFlow accounting units (bytes). They
are **not** a measurement or cap of process RSS. External application allocations, driver/framework
memory, allocator fragmentation and runtime scratch are unobservable to EdgeFlow and are covered only
by the safety reserve carried in the advisory budget signal.

## Proposed names and files (internal; none in a public header)

| Path | Symbols | Assignment |
|---|---|---|
| `core/src/resource/accounting.h/.cpp` | `ResourceCategory`, `AmountKind`, `Amount`, `ResourceEntry`, `CategoryTotals`, `AccountingSnapshot`, `describe` | A01 |
| `core/src/resource/budget.h/.cpp` | `BudgetSignal`, `BudgetInputs`, `BudgetSnapshot`, `BudgetResult`, `compute_budget`, `tighten_for_pressure` | A02 |
| `core/src/resource/eviction.h/.cpp` | `EvictionCandidate`, `EvictionRecommendation`, `recommend_eviction` (pure) | A05 |
| `core/src/resource/governor.h/.cpp` | `ReservationRequest`, `ReservationResult`, `OutstandingReservation`, `ReservationToken`, `DeadlineFeasibility`, `AdmissionRequest`, `AdmissionOutcome`, `AdmissionReason`, `AdmissionDecision`, `ResourceGovernor` | A03/A04/A05 |
| `tests/unit/test_resource_accounting.cpp` | `EdgeFlowResourceAccountingTest` | A01 |
| `tests/unit/test_resource_budget.cpp` | `EdgeFlowResourceBudgetTest` | A02 |
| `tests/unit/test_resource_governor.cpp` | `EdgeFlowResourceGovernorTest` | A03–A05 |
| `tests/unit/test_resource_concurrency.cpp` | `EdgeFlowResourceConcurrencyTest` | A06 |

## Scope and non-goals

**In:** the files above, their tests, CMake registration, curriculum pages and ADR-0009.

**Out:** engine/ABI integration of a budget field, real session/lease objects (`core/src/session/` is
proposed only), OS pressure signals (host has none), device pressure validation, W6 scheduling/deadline
feasibility computation (only a pass-through input), W3 arena sizing.

## Done when

`ctest --test-dir build` 39/39 (35 EdgeFlow), `ctest -R EdgeFlow` 35/35 in build/release/sanitize/tsan,
`libedgeflow.dylib` 21 `ef_*` exports and 0 ExecuTorch symbols, `core/include/edgeflow/` untouched, and
the concurrency test passes in the TSan lane.

## Unresolved policy questions

1. Whether a future `ef_engine_config` revision gains an additive `memory_budget_bytes` field (ABI v2) —
   out of W5.
2. Whether class caps belong to the governor configuration or to a W6 scheduler policy record.
3. Whether pressure recovery (hysteresis) is needed; monotone step-down is implemented first.
