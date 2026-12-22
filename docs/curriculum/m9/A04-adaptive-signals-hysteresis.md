# M9-A04 — Adaptive Signals and Hysteresis

**Status:** done (host/core; ADR-0026) · **Tests:** `EdgeFlowReliabilityUnitTest`, `EdgeFlowReliabilityAbiTest`

## Implemented
- Pure `ef_adaptive_evaluate(policy, snapshot, state)`: snapshot timestamp/workload/window + four signals (thermal, queue latency, admission pressure, memory pressure) each with value/source/confidence/freshness/age; unknown/stale/confidence/age gates define fresh signals.
- Policy (versioned, bounded): max background concurrency 2..8, reduced 1..max-1, allow defer best-effort, min confidence, max age, serious/critical/recovery dwells. Levels: 0 baseline slots=max, 1 reduced slots, 2 defer best-effort (0 slots); model quality changes are intentionally NOT applied here (must go through A03 approval).
- Triggers: fresh thermal critical/shutdown, memory critical, admission high -> severe target 2; thermal serious, latency elevated/high, admission moderate, memory warning -> high target 1; defer permission absent clamps target to 1. Downshift steps one level at a time after target dwell; sustained target holds degraded; recovery steps up one level at a time after recovery dwell only when all signals are fresh and no unknown/stale.
- Conservative behavior: unknown/stale signals never upshift (hold current, explicit flags/reasons); conflicting fresh nominal vs high/severe picks max severity, flags conflict and reason; time regression holds; policy version mismatch `EF_STALE`; rejected proposal leaves state unchanged because decision contains `next_state` proposal only and controller owns no session/worker/runtime handle. M4/M5 owners apply accepted proposals at safe boundaries.

## Evidence / acceptance
- Unit + C11: nominal baseline; unknown baseline no upshift; hot serious dwell downshift level1; cool-before-dwell resets (no flapping); critical escalation level2 defer; unknown/stale block upshift; cool dwell gradual upshift level1 then 0; conflicting signals conservative conflict reason; time regression; policy version stale; deterministic replay hash; negative controls `adaptive_flapping` and `optimistic_unknown_signal` detected. Device thermal/pressure semantics/thresholds remain provisional/Unverified.
