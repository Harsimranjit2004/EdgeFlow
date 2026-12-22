# M4-A06 — Concurrency and Device Conformance Gate

**Status:** host arm64 Pass; physical Android/iOS, emulators/simulators, Release/sanitizer runtime, OS memory behavior **Unverified** (ADR-0021)
**Evidence:** `scripts/run_m4_session_gate.py` -> `docs/evidence/m4/`
**Report/matrix:** `docs/m4/session-gate-report.md`, `docs/m4/session-gate-matrix.md`

## Implemented
- Scenario matrix: single/multiple model identities (tinycnn v1/v2 fixtures), same/different runtime keys, active leases 0..2, M1 activation change, accounted resource pressure, close/drain/cancel/quarantine points.
- Gate requires all 8 machine-readable M4_CASEs PASS, unit suite (`EdgeFlowSessionManagerUnitTest`), C11 public-ABI suite (`EdgeFlowSessionAbiTest`), full host `ctest` 55/55, public ABI inventory 79/79, public-header runtime-neutrality scan and log privacy scan; writes JSON evidence with source revision, hashes, metrics, matrix rows and permitted claims.
- TinyCNN golden parity (v1/v2 fixtures) max abs error 2.23517418e-08, atol 1e-5 / rtol 1e-4 (unchanged M0 tolerance).
- Negative controls embedded: double/stale lease release, stale session release, over-admission EF_QUOTA, close-during-load cleanup, quarantine-blocked reuse, argument/stale errors, provider unavailable.
- Platform matrix: host arm64 Pass for session invariants; physical Android/iOS, Android emulator, iOS simulator, Release runtime, sanitizer runtime archives, other models and OS-memory-equality/OOM claims Unverified/not claimed; M5 global scheduler out of scope.

## Acceptance / handoff
- Leases/reservations balance on all tested paths; active sessions never evicted/closed prematurely; double close/stale lease safe; adapter concurrency limits obeyed; accounting within configured budget; mobile rows explicitly Unverified.
- Stable session/lease contract handed to M5 scheduler/admission; M14/later device gate owns full mobile integration evidence.
