# ADR-0026 — M9 Reliability and Adaptive Behavior

**Status:** accepted (owner-supplied M9 guides) · **Date:** 2026-12-22 · **Owner:** Harsimranjit Singh
**Consumes:** M1–M8

## Decisions

### Failure taxonomy / recovery matrix (A01)

* Additive `ef_reliability.h` (12 exports; inventory 133). Failure classification is a pure value function over stable status + context `{operation boundary, idempotency, side_effects_possible, stable_code, native_code, native_category token, flags}` returning class (UNKNOWN/TRANSIENT/PERMANENT/POLICY/CAPABILITY_UNKNOWN/CANCELLATION/TIMEOUT/RESOURCE/TRUST/RUNTIME/GRAPH/LIFECYCLE/FATAL_INVARIANT), retryability potential, cleanup owner (M1–M8, single owner by boundary), recovery hint, user action and M7 telemetry reason.
* Unknown statuses/classes default to `UNKNOWN` with no automatic retry/fallback and surface to caller; fatal-invariant flag overrides to fatal, retryable=0 and `SURFACE_FATAL`; cancellations never retry; capability-unknown is distinct from unsupported; native numeric code preserved, unsafe `native_category` pruned (flag bit0) with no paths/raw strings echoed. Operation classes: idempotent / compensatable / non-retryable / unknown; non-idempotent or unknown never auto-retry; compensatable only with explicit policy and compensation flag.

### Bounded retries, breakers, quarantine (A02)

* Pure `ef_retry_decide`: attempts 1..8 total, deterministic capped doubling backoff (no jitter v1), total time budget/deadline stop (backoff must fit remaining budget), cancellation stop, breaker-open stop, stale policy-version explicit stop (`STOP_POLICY`, flag), fatal/unknown/non-idempotent stops; cleanup owner copied; single retry owner per operation (no cross-layer amplification; M5 owns queue/deadline, M4 cleanup).
* Scoped versioned `ef_reliability_engine_t` circuit breakers keyed by allowlisted scope token (model/runtime/backend/provider key): closed/open/half-open transitions deterministic for fixed events; failure threshold 1..16 within optional sliding window; cancellation/expected-unsupported/caller-invalid/unknown outcomes ignored; cooldown; half-open admit bounded probe permits, require configured successes to close, probe failure reopens with full cooldown; reset; time regression explicit error; max scopes bounded (new scopes fail `EF_QUOTA`). Breaker blocks new attempts; M4 remains sole session drain/quarantine/close owner — no duplicate cleanup. Breaker state is process-lifetime scoped policy state, not a native handle or process-crash persistence claim.

### Explicit fallback / degradation ladder (A03)

* Pure `ef_fallback_decide` over caller-declared ordered ladder (1..8 candidates, index0 must be PREFERRED): candidates carry exact identity (step id/kind, model id/version/variant/digest, runtime, backend, precision) + owner-verified facts (`compatible` tri-state, trusted, contract_matches, available, stale_snapshot, semantic_change, quality_rank). Selection rejects UNKNOWN capability (not optimistic), incompatible, stale snapshot, untrusted, contract mismatch, unavailable, quality below policy floor, step not allowed, missing semantic flag for lower precision/quality/alternative, semantic change without `allow_semantic_change`, quality reduction without `allow_quality_reduction`, and any fallback without `allow_fallback`.
* Decision records selected identity, original trigger status/failure class, semantic-change flag, fallback bit and rejected candidate indices/reasons online; if none qualifies returns structured failure (`selected=0`, no invented child); M1/M3/M8 owners supply facts/resolver compatibility; output semantics difference surfaced; no registry mutation.
* `ef_fallback_recovery_decide`: preferred restoration only when preferred is eligible, times monotonic, and stable for `recovery_dwell_ns` (pending reports remaining); already-preferred/not-eligible/time-invalid explicit — prevents flapping.

### Adaptive signals and hysteresis (A04)

* Pure `ef_adaptive_evaluate`: snapshot with monotonic timestamp, workload class, observation window and four signals (thermal, queue latency, admission pressure, memory pressure), each with value/source/confidence/freshness/age. Fresh = value≠unknown, source≠unknown, confidence≥min, freshness=FRESH, age≤max. Policy validates max/reduced background concurrency, defer permission, min confidence, max age and serious/critical/recovery dwells.
* Levels: 0 baseline (max background slots), 1 reduced background concurrency, 2 defer best-effort (0 slots); quality/model changes are NOT performed by adaptive controller (must go through A03 approval). Fresh severe signals (thermal critical/shutdown, memory critical, admission high) target level2; high signals (thermal serious, latency elevated/high, memory warning, admission moderate) target level1. Downshift steps one level at a time after target dwell; sustained target holds degraded; recovery steps up one level at a time after recovery dwell only when all signals fresh and no unknown/stale.
* Conservative rules: unknown/stale signals never upshift (hold current, flags + explicit reason); conflicting fresh nominal vs high/severe signals select max severity and set conflict flag; time regression holds; policy version mismatch `EF_STALE`. Decision is a proposal containing `next_state`; M4/M5 owners apply accepted proposals at safe scheduling/request boundaries; rejected proposal leaves current state unchanged. Controller owns no session/worker/runtime handle.

### Replay / telemetry / conformance (A05)

* Unit `EdgeFlowReliabilityUnitTest` + C11 `EdgeFlowReliabilityAbiTest` (3 cases) cover taxonomy/owners/privacy, boundary fault classification, retry/budget/deadline/cancel/compensation, breaker transitions/isolation/ignored outcomes/time/scope limit, fallback ladder policy/unknown/facts/recovery, adaptive hot/cool/conflict/unknown/stale/time/rejection, deterministic replay hash (identical across repeated trace), and M7 telemetry publication (disabled default no storage; enabled stores attempt + quarantine ERROR events; raw path/non-hex digest rejected privacy; safe IDs/tokens only).
* Five negative controls detected: unbounded_retries, hidden_fallback, breaker_scope_leak, adaptive_flapping, optimistic_unknown_signal.
* Gate `scripts/run_m9_reliability_gate.py`: 3/3 cases, 5/5 controls, replay hash/metrics, ctest 65/65, ABI 133/133, header neutrality, privacy scan, clean revision. Evidence `docs/evidence/m9/{reliability-gate.json,m9-conformance.log}` contains decisions/IDs/digests/timings only.
* Telemetry: public `ef_reliability_publish_attempt` maps attempt/breaker/quarantine events to M7 closed `ERROR` events with existing reason/status schema and validated tokens; engine emits ERROR events on breaker state transitions; no new M7 event codes/schema change; no raw inputs/outputs/paths.

## Consequences / risks

* Host arm64 only with fixture adaptive signals; physical Android/iOS thermal/memory signal semantics, thresholds and device pressure validation remain **Unverified** until post-M14 device tests; thresholds labeled provisional. Device performance/quality impact of each degradation step unverified. No in-process process-crash recovery claim; restart invariants limited to M1/M4 persisted owners.
* Breaker and adaptive state are in-memory per engine handle; persistence/restart behavior is app-owned; explicit reset only.
* Adaptive controller proposes; owner acceptance is required; host slice does not add M5 runtime policy-change ABI — safe-boundary application is a caller/owner responsibility documented here and tested through proposal/commit discipline.
* M8/M3 candidate facts and contract matches are supplied read-only by owners; M9 does not re-run resolution or alter M1 registry identity; fallback decisions attach metadata only.
* No network/provider implementations, no M10 streaming, no M14 facade/npm SDK; quality downgrade models must be declared candidates approved by app policy.

## References

`docs/curriculum/m9/README.md` (A01–A05); `docs/m9/reliability-gate-report.md` + `reliability-gate-matrix.md`; milestone `M09-reliability-and-adaptive.md`; tests/gate above.
