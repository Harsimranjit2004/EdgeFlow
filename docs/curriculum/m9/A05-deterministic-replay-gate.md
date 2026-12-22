# M9-A05 — Deterministic Replay and Reliability Gate

**Status:** host arm64 Pass; physical device thermal/pressure, device performance/quality impact, release/sanitizer, real platform signal providers, in-process crash recovery, M10 streaming, M14 facade **Unverified/out of scope** (ADR-0026)
**Evidence:** `scripts/run_m9_reliability_gate.py` -> `docs/evidence/m9/`
**Report/matrix:** `docs/m9/reliability-gate-report.md`, `docs/m9/reliability-gate-matrix.md`

## Implemented gate coverage
- Failure-to-policy matrix: taxonomy/status/owner/privacy, boundary fault classification sweep, retry budget/deadline/cancel/compensation/stale/fatal stops, breaker closed/open/half-open/probe/reset/scope isolation/ignored outcomes, fallback policy/facts/unknown/recovery dwell, adaptive dwell/recovery/no-flap/unknown/stale/conflict/time/policy-stale.
- Deterministic replay: unit and C11 replay identical fixed retry/adaptive trace to identical decision stream/hash; unit prints `M9_METRIC replay_hash`; conformance `replay_hash` identical across two replays.
- Negative controls detected: `unbounded_retries`, `hidden_fallback`, `breaker_scope_leak`, `adaptive_flapping`, `optimistic_unknown_signal`.
- Telemetry: disabled default publish stores nothing; enabled M7 closed sink stores attempt + quarantine ERROR events with safe IDs/tokens; raw path token/non-hex digest rejected as `EF_RELIABILITY_ERR_PRIVACY`; no raw payloads in errors/evidence.
- Full host `ctest` **65/65**, public ABI **133/133** (M9 +12), headers runtime-neutral, privacy scan, clean revision.
- Release wording: host reliability rows may pass; physical Android/iOS thermal/pressure validation remains Unverified and cannot be claimed as device support until post-M14 phone tests.

## Acceptance / handoff
- Retries/breakers bounded and deterministic; fallback/degradation explicit, compatible, authorized and observable; adaptive uses hysteresis/conservative unknown rules and safe-boundary proposals; evidence binds revision, policy versions, pins/IDs, hashes and metrics without payloads.
- Delivers M9 report and failure/cancel policy for M10 streaming reuse; physical device pressure validation plan remains open.
