# M5 Scheduler and Admission Compatibility / Invariant Matrix

**Policy:** ADR-0022 · **Evidence:** `docs/evidence/m5/scheduler-gate.json`, `docs/evidence/m5/m5-conformance.log`
**Executed platform:** macOS arm64 host, ExecuTorch 1.5.0+985c1cec Debug archives, policy v1
**Golden tolerance:** atol 1e-5 / rtol 1e-4 (TinyCNN session task) · **Observed:** 2.23517418e-08

Status: **Pass** (executed on declared host tuple), **Unverified** (not executed/not
claimed), **Not claimed**, **Out of scope**.

| # | Requirement | Evidence | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|---|
| 1 | Config/policy-version/handle validation fail closed | unit + C11 | Pass | — | — | — | — |
| 2 | Deterministic admission decisions/reasons; replay identical + SHA-256 | unit replay trace | Pass | — | — | — | — |
| 3 | Strict unknown estimate rejects `ESTIMATE_UNKNOWN` | unit + C11 | Pass | — | — | — | — |
| 4 | Best-effort unknown estimate queues with explicit reason | unit + C11 | Pass | — | — | — | — |
| 5 | Class bands and priority range 0..31 enforced | unit + C11 | Pass | — | — | — | — |
| 6 | Interactive never outranked by background (class precedence) | unit | Pass | Unverified | Unverified | Unverified | Unverified |
| 7 | Aging raises lower priority within class, capped at class ceiling | unit barrier | Pass | — | — | — | — |
| 8 | Equal-priority FIFO tie-break | unit | Pass | — | — | — | — |
| 9 | Per-class queue capacity bounds + saturation reject `QUEUE_FULL` | unit | Pass | — | — | — | — |
| 10 | Expired deadline rejected at submit before resources | unit + C11 | Pass | — | — | — | — |
| 11 | Infeasible deadline rejected using conservative estimate + queue wait | unit + C11 | Pass | — | — | — | — |
| 12 | Queued task expires while worker busy -> CANCELLED/EF_TIMEOUT/DEADLINE | unit barrier | Pass | — | — | — | — |
| 13 | Oversize resource request -> EF_QUOTA/OVERSIZE | unit + C11 | Pass | — | — | — | — |
| 14 | Budget exhaustion -> EF_QUOTA/BUDGET_EXHAUSTED + safe victim hints | unit | Pass | — | — | — | — |
| 15 | No M4 governor + resource request -> RESOURCE_UNAVAILABLE | unit + C11 | Pass | — | — | — | — |
| 16 | Reservation committed before queue/dispatch, released exact-once | unit + C11 | Pass | — | — | — | — |
| 17 | Reservation release on completion/failure/cancel/shutdown | unit | Pass | — | — | — | — |
| 18 | Queued cancellation immediate, idempotent, frees slot/reservation | unit | Pass | — | — | — | — |
| 19 | Running cancel unsupported: pending, output discarded at boundary | unit | Pass | — | — | — | — |
| 20 | Cooperative cancellation-capable executor observes flag | unit fake | Pass | — | — | — | — |
| 21 | Completion wins cancellation race; post-completion cancel no-op | unit + C11 | Pass | — | — | — | — |
| 22 | Fixed worker bound; max running <= worker_count; no per-graph threads | unit + C11 | Pass | — | — | — | — |
| 23 | Worker execution through M4 session lease + golden parity | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 24 | Task output taken exactly once; retained buffer survives destroy/close | unit + C11 | Pass | — | — | — | — |
| 25 | Failed task surfaces error and releases reservation | unit | Pass | — | — | — | — |
| 26 | Scheduler shutdown cancels queued/requests running/joins/rejects new | unit | Pass | — | — | — | — |
| 27 | Stale task/scheduler handles rejected safely | C11 | Pass | — | — | — | — |
| 28 | Negative controls detected (over-admission, queue, expiry, double release) | gate | Pass | — | — | — | — |
| 29 | Public headers runtime-neutral; ABI inventory 88/88; ctest 57/57 | gate | Pass | — | — | — | — |
| 30 | Log privacy scan (no raw model input/output/app payload) | gate | Pass | — | — | — | — |
| 31 | Physical Android/iOS scheduler/deadline behavior | not executed | Unverified | Unverified | Unverified | — | — |
| 32 | Android emulator / iOS simulator scheduler behavior | not executed | Unverified | — | — | Unverified | Unverified |
| 33 | Device performance, deadline precision, overhead, jetsam kills | host only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 34 | Cross-class starvation freedom under continuous higher-class load | not guaranteed by policy v1 | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
| 35 | Exact OS RSS/GPU memory control or OOM prevention | estimates only | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
| 36 | Native kernel interruption on in-flight cancel | adapter reports unsupported | Unverified | Unverified | Unverified | Unverified | Unverified |
| 37 | Learned/adaptive policy; mobile developer facade | not implemented | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 38 | M6 graph DAG support | next milestone | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
