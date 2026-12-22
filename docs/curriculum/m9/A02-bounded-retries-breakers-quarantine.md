# M9-A02 — Bounded Retries, Circuit Breakers, and Quarantine

**Status:** done (host/core; ADR-0026) · **Tests:** `EdgeFlowReliabilityUnitTest`, `EdgeFlowReliabilityAbiTest`

## Implemented
- Pure `ef_retry_decide`: attempts 1..8 total, deterministic capped doubling backoff (jitter none v1), total time budget/deadline stop (retry backoff must fit remaining budget), cancellation stop, breaker-open stop, stale policy version explicit `STOP_POLICY` (flag), fatal/unknown/non-idempotent/compensation-required stops; cleanup owner copied; one retry owner per operation (no cross-layer amplification).
- Scoped versioned circuit breaker engine (`ef_reliability_engine_t`, opaque token handle; state is versioned policy state keyed by allowlisted scope token model/runtime/backend/provider): closed/open/half-open deterministic transitions; threshold 1..16 eligible failures with optional sliding window; cooldown; half-open permits bounded concurrent probes and requires configured successes to close; probe failure reopens with full cooldown; explicit reset; time regression rejected; max scopes bounded (`EF_QUOTA` on limit).
- Only transient/permanent/timeout outcomes are eligible failures; cancellation, expected-unsupported, caller-invalid and unknown outcomes are ignored and cannot trip health. Scope isolation keeps other model/runtime keys available. Breaker blocks new attempts; M4 remains sole session drain/quarantine/close owner (no duplicate cleanup).
- Breaker transitions emit M7 `ERROR` telemetry events (bounded closed sink, disabled default no storage).

## Evidence / acceptance
- Unit + C11 threshold open, blocked allow with cooldown, scope isolation, half-open single probe deny, probe success close, retrip/probe failure reopen, reset, time regression, scope limit, ignored outcomes; negative controls `unbounded_retries` and `breaker_scope_leak` detected; deadline/attempt/cancel/compensation decision matrix.
