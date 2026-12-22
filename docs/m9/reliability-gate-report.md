# M9 Reliability and Adaptive Behavior Release Gate Report

**Gate:** M9 — Reliability and Adaptive Behavior (host/core + additive public C ABI slice)
**Policy / decision:** ADR-0026 · **Evidence:** `docs/evidence/m9/reliability-gate.json`, `docs/evidence/m9/m9-conformance.log`
**Matrix:** `docs/m9/reliability-gate-matrix.md` · **Owner:** Harsimranjit Singh
**Date:** 2026-12-22 · **Branch:** `main` (merged from `m9-reliability-adaptive`)

## 1. Outcome

**Host arm64 gate: PASS** for the implemented M9 scope. Required C11 conformance cases **3 / 3 PASS**; unit suite pass with **5 / 5 negative controls DETECTED** (unbounded_retries, hidden_fallback, breaker_scope_leak, adaptive_flapping, optimistic_unknown_signal); deterministic replay hashes match across repeated traces; full host `ctest` **65 / 65**; public ABI inventory **133 / 133** (M0 21 + M1 26 + M2 10 + M3 6 + M4 16 + M5 9 + M6 4 + M7 9 + M8 20 + M9 12 additive); headers runtime-neutral; privacy scan pass. **Unverified:** physical device thermal/pressure validation, device-specific thresholds/signal semantics, device performance/quality impact of degradation, release/sanitizer/large-model behavior, real platform providers. **Out of scope:** in-process process-crash recovery, M10 streaming, M14 facade.

## 2. Evaluated tuple

| Item | Value |
|---|---|
| Source revision | `source_revision.commit` in `docs/evidence/m9/reliability-gate.json` (`dirty` false required) |
| Platform | macOS arm64 host only; fixture adaptive snapshots (no device thermal API) |
| Public ABI | additive `ef_reliability.h` 12 exports; inventory 133; no existing symbol/struct changed |
| Taxonomies | 13 failure classes, 14 operation boundaries, 4 idempotency classes, 10 owners, closed retry/breaker/fallback/adaptive reasons |
| Retry bounds | attempts 1..8 total; deterministic capped doubling backoff; total time budget/deadline stop; cancellation/breaker/stale/fatal stops; no jitter v1 |
| Breaker | scoped allowlisted key; threshold 1..16; window/cooldown; 1..4 half-open probes; 1..4 probe successes; ignore cancelled/unsupported/caller-invalid/unknown; max 64 scopes |
| Fallback | 1..8 ordered declared ladder; preferred index0; policy gates fallback/semantic/quality/step-mask/quality-floor; recovery dwell; unknown/incompatible reject |
| Adaptive | 4 measured signals with provenance; levels 0 baseline / 1 reduced background / 2 defer best-effort; serious/critical/recovery dwell; unknown/stale/conflict/time none-upshift; proposal-only |
| Telemetry | M7 closed ERROR events for attempt/breaker/quarantine via existing schema; disabled default; invalid tokens/digests rejected privacy; evidence safe IDs/metrics/hashes only |
| Replay | unit `replay_hash` and C11 `replay_hash` deterministic; printed in evidence metrics |
| Evidence | `cases`, `negative_controls`, `metrics`, `artifacts` in `docs/evidence/m9/reliability-gate.json`; no payloads/raw inputs/outputs |

## 3. Matrix summary

Executed host rows Pass; device/pressure and out-of-scope rows Unverified/not claimed — see `docs/m9/reliability-gate-matrix.md`.

## 4. Permitted product statements (bounded)

* Failure taxonomy maps stable EdgeFlow statuses + context to explicit classes, idempotency-aware retryability, single cleanup/recovery owner, recovery hint, user action and telemetry reason; unknown statuses default to no automatic retry/fallback; fatal invariants are surfaced; unsafe native category strings are pruned while numeric codes are kept.
* Retries are bounded by attempts, total deadline budget, cancellation, breaker-open and stale policy; backoff is deterministic capped exponential (no jitter); non-idempotent operations never retry; compensatable operations require explicit policy; one retry owner per operation.
* Circuit breakers are scoped/versioned, deterministic closed/open/half-open with cooldown, bounded probe permits/success threshold, failure windows, reset, time-regression rejection and scope isolation; cancellations/unsupported/caller-invalid/unknown do not trip health; M4 remains sole quarantine/close owner.
* Fallback/degradation is explicit, ordered and policy-approved: unknown capability, incompatible/stale/untrusted/contract-mismatched/unavailable candidates, forbidden semantic/quality downgrade, disallowed steps and below-floor quality reject; selected identity + semantic difference + original trigger are recorded; no candidate yields structured failure, never substitution; preferred recovery requires dwell.
* Adaptive policy is pure/deterministic over measured signal snapshots with provenance; downshift/recovery use dwell and step one level at a time; unknown/stale signals never upshift; conflicts take conservative max severity; time regression holds; changes are proposals applied only by M4/M5 owners at safe boundaries; quality/variant changes are excluded here.
* Fixed traces replay deterministically; five negative controls are detected; attempts/breaker transitions/quarantine reasons are published via M7 bounded privacy-safe telemetry; host ctest 65/65 and ABI 133/133.

Statements **not** permitted: "physical device thermal/pressure validated", "device-specific thresholds verified", "in-process process-crash recovery supported", "OOM/jetsam prevention", "quality impact measured on device", "React Native/npm SDK exists".

## 5. Remaining risks / follow-ups

1. **Device thermal/pressure Unverified** — host fixture snapshots only; thresholds provisional until post-M14 physical Android/iOS tests with OS/runtime/run IDs.
2. **Proposal-only safe boundary** — adaptive controller does not mutate M4/M5 directly; host slice adds no M5 runtime policy-change ABI; owner acceptance/application discipline is documented and tested as proposal/commit contract, not end-to-end device adaptation.
3. **Breaker/adaptive state in-memory** — per engine handle; no persistence across process restart; explicit reset only; no process-crash recovery claim.
4. **Fallback facts owner-supplied** — M1/M3/M8 provide compatibility/trust/contract facts; M9 does not re-resolve or mutate registry identity; no default fallback candidates.
5. **Telemetry maps to existing M7 ERROR schema** — no new event codes; richer attempt/quarantine details are represented via existing reason/status/IDs; no raw diagnostics.
6. **Quality/performance impacts unmeasured** — host Debug only; degradation cost/quality tradeoffs on device unverified; no M10 streaming/M14 facade integration.
7. **No jitter v1** — deterministic backoff by design; jitter policy other than none rejected until a deterministic policy is approved.
