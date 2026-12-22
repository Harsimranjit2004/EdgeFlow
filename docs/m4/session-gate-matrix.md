# M4 Sessions and Leases Compatibility / Concurrency Matrix

**Policy:** ADR-0021 · **Evidence:** `docs/evidence/m4/session-gate.json`, `docs/evidence/m4/m4-conformance.log`
**Executed platform:** macOS arm64 host, ExecuTorch 1.5.0+985c1cec Debug archives
**Models:** tinycnn.pte sha256 `b1b35f7744705562f63964390c928152340fdc41e7d79bbe558fafaf209168c3` v1/v2 fixtures
**Golden tolerance:** atol 1e-5 / rtol 1e-4 · **Observed max abs error:** 2.23517418e-08

Status: **Pass** (executed on declared host tuple), **Unverified** (not executed/not
claimed), **Not claimed**, **Out of scope**.

| # | Requirement | Evidence | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|---|
| 1 | Manager config validation fails closed | unit + C11 | Pass | — | — | — | — |
| 2 | Exact key includes version/digest/runtime/platform/config/precision/backend | unit + C11 | Pass | — | — | — | — |
| 3 | Concurrent same-key open single-flight (one load) | unit barrier + C11 pthreads | Pass | Unverified | Unverified | Unverified | Unverified |
| 4 | Same-key failure shared by waiters, reservations released | unit barrier | Pass | Unverified | Unverified | Unverified | Unverified |
| 5 | Pool reuse (pool_hits) and new attempt after failure/close | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 6 | Close/shutdown during LOADING cancels and cleans once | unit barrier | Pass | Unverified | Unverified | Unverified | Unverified |
| 7 | Lease acquire/release balanced; working set reserved/released | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 8 | Double/stale/foreign lease release rejected `EF_INVALID_HANDLE` | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 9 | Two-lease close drain; adapter closes once on last release | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 10 | Output owned buffer readable after later run/close | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 11 | Session handle double/stale release + released-handle operations | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 12 | Manager shutdown EF_BUSY while leased; OK after release | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 13 | Explicit quarantine blocks lease/execute/open; reason observed | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 14 | Auto quarantine after failure threshold (fake adapter failures) | unit | Pass (fake adapter) | Unverified | Unverified | Unverified | Unverified |
| 15 | Quarantine recovery = close + fresh reopen attempt | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 16 | Pool capacity max_sessions enforced for new keys | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 17 | Distinct keys: version/digest/execution config/group separation | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 18 | Global max_concurrent_executions cap -> EF_BUSY, observed max | unit | Pass | Unverified | Unverified | Unverified | Unverified |
| 19 | Per-session adapter serialization (no concurrent adapter entry) | unit barrier | Pass | Unverified | Unverified | Unverified | Unverified |
| 20 | Accounted budget: EF_QUOTA on over-budget load/lease | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 21 | Load/validation failure releases both reservations + adapter once | unit | Pass | Unverified | Unverified | Unverified | Unverified |
| 22 | Memory pressure tightens budget; idle evicted; leased protected | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 23 | Pressure rejects future admission over tightened budget | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 24 | M1 activation change does not retarget pinned v1 session/lease | C11 (v1/v2) | Pass | Unverified | Unverified | Unverified | Unverified |
| 25 | TinyCNN golden parity through session execute/lease execute | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 26 | Public headers runtime-neutral; no ExecuTorch tokens | gate scan + C11 | Pass | — | — | — | — |
| 27 | Public ABI inventory 79/79; ABI v1 additive; `EF_BUSY` additive | `check_public_abi.py` | Pass | — | — | — | — |
| 28 | Full host regression suite 55/55 | `ctest` | Pass | — | — | — | — |
| 29 | Log privacy scan | gate script | Pass | — | — | — | — |
| 30 | Physical Android session execution | not executed | Unverified | Unverified | — | — | — |
| 31 | Physical iOS session execution | not executed | Unverified | — | Unverified | — | — |
| 32 | Android emulator / iOS simulator sessions | not executed | Unverified | — | — | Unverified | Unverified |
| 33 | Release-optimized runtime sessions | Debug archives only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 34 | Sanitizer-instrumented runtime session lanes | not built/run | Unverified | Unverified | Unverified | Unverified | Unverified |
| 35 | Other models/dtypes/shapes/operators | not exercised | Unverified | Unverified | Unverified | Unverified | Unverified |
| 36 | Real-device failure injection for auto quarantine | fake adapter only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 37 | Device OS memory-pressure signals integration | config API only; advisory | Unverified | Unverified | Unverified | Unverified | Unverified |
| 38 | Exact OS RSS/GPU memory accounting or OOM prevention | accounting estimates only | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
| 39 | M5 global scheduler priority/deadline/fairness | not implemented | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 40 | Mobile facade exposure of M1/M2/M3/M4 APIs | frozen M0 21-function facades | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
