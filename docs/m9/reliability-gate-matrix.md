# M9 Reliability + Adaptive Compatibility / Invariant Matrix

**Policy:** ADR-0026 · **Evidence:** `docs/evidence/m9/reliability-gate.json`, `docs/evidence/m9/m9-conformance.log`
**Executed platform:** macOS arm64 host, fixture adaptive signal snapshots

Status: **Pass** (host executed), **Unverified** (not executed/not claimed), **Out of scope**.

| # | Requirement | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|
| 1 | Stable failure taxonomy/status/class mapping | Pass | — | — | — | — |
| 2 | Operation idempotency classification; non-idempotent never retries | Pass | — | — | — | — |
| 3 | Single cleanup owner per boundary; M4 owns execute/session cleanup | Pass | — | — | — | — |
| 4 | Unknown failure defaults no retry/fallback; fatal surfaced | Pass | — | — | — | — |
| 5 | Privacy-safe native cause (numeric kept, unsafe category pruned) | Pass | — | — | — | — |
| 6 | Retry attempts 1..8 capped deterministic backoff | Pass | — | — | — | — |
| 7 | Retry deadline/total budget, cancel, breaker-open stops | Pass | — | — | — | — |
| 8 | Compensatable retry requires explicit policy; stale policy stops | Pass | — | — | — | — |
| 9 | Breaker threshold/window closed->open deterministic | Pass | — | — | — | — |
| 10 | Breaker open blocks with cooldown; half-open probe permit bounded | Pass | — | — | — | — |
| 11 | Probe success closes; probe failure reopens; reset explicit | Pass | — | — | — | — |
| 12 | Cancel/unsupported/caller-invalid/unknown do not trip breaker | Pass | — | — | — | — |
| 13 | Breaker scope isolation; max scopes bounded; time regression rejected | Pass | — | — | — | — |
| 14 | M4 sole quarantine/close owner; breaker only blocks attempts | Pass | — | — | — | — |
| 15 | Fallback ordered declared ladder; preferred index0 mandatory | Pass | — | — | — | — |
| 16 | Fallback policy gates fallback/semantic/quality/step-mask/quality-floor | Pass | — | — | — | — |
| 17 | Unknown capability/incompatible/stale/untrusted/contract/unavailable reject | Pass | — | — | — | — |
| 18 | Selected identity/trigger/semantic flag/rejected reasons recorded | Pass | — | — | — | — |
| 19 | No compatible candidate returns structured failure, no substitution | Pass | — | — | — | — |
| 20 | Preferred recovery required stable dwell; time invalid explicit | Pass | — | — | — | — |
| 21 | Adaptive signal provenance confidence/freshness/age gates | Pass | — | — | — | — |
| 22 | Adaptive serious/critical dwell downshift one level at a time | Pass | Unverified | Unverified | Unverified | Unverified |
| 23 | Adaptive cool recovery dwell gradual restore | Pass | Unverified | Unverified | Unverified | Unverified |
| 24 | Hysteresis no flapping on oscillating below-dwell signals | Pass | — | — | — | — |
| 25 | Unknown/stale signals never upshift; time regression holds | Pass | — | — | — | — |
| 26 | Conflicting signals choose conservative max severity | Pass | — | — | — | — |
| 27 | Policy version stale explicit; rejected proposal leaves state unchanged | Pass | — | — | — | — |
| 28 | Adaptive proposal-only, no worker/session/runtime handle mutation | Pass | — | — | — | — |
| 29 | Deterministic replay of fixed trace matches hash (unit + C11) | Pass | — | — | — | — |
| 30 | Five negative controls detected | Pass | — | — | — | — |
| 31 | Attempt/breaker/quarantine telemetry via M7 closed ERROR events | Pass | — | — | — | — |
| 32 | Telemetry disabled default; privacy rejects paths/non-hex digests | Pass | — | — | — | — |
| 33 | Bound fault injection at each boundary classified with owner | Pass | — | — | — | — |
| 34 | Exact-once cleanup invariants (persisted res/session/registry) | Pass (inherited M4/M5/M6 tests) | Unverified | Unverified | Unverified | Unverified |
| 35 | Public headers neutral; ABI 133/133; ctest 65/65 | Pass | — | — | — | — |
| 36 | Physical Android/iOS thermal/pressure validation | Unverified | Unverified | Unverified | — | — |
| 37 | Emulator/simulator thermal/pressure validation | Unverified | — | — | Unverified | Unverified |
| 38 | Device-specific thresholds/signal semantics | Unverified | Unverified | Unverified | Unverified | Unverified |
| 39 | Device performance/quality impact of each degradation step | Unverified | Unverified | Unverified | Unverified | Unverified |
| 40 | Release/sanitizer/large-model reliability stress | Unverified | Unverified | Unverified | Unverified | Unverified |
| 41 | In-process native process-crash recovery | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 42 | M10 streaming integration / M14 mobile facade / real providers | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 43 | OOM/jetsam/exact OS memory guarantees | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
