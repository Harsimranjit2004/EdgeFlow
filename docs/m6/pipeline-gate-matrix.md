# M6 Model-Call DAG Compatibility / Invariant Matrix

**Policy:** ADR-0023 · **Evidence:** `docs/evidence/m6/pipeline-gate.json`, `docs/evidence/m6/m6-conformance.log`
**Executed platform:** macOS arm64 host, ExecuTorch 1.5.0+985c1cec Debug, M5 policy v1
**Golden tolerance:** atol 1e-5 / rtol 1e-4 (TinyCNN model + scale_bias) · **Observed:** 1.1920929e-07

Status: **Pass** (executed on declared host tuple), **Unverified** (not executed/not claimed), **Not claimed**, **Out of scope**.

| # | Requirement | Evidence | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|---|
| 1 | Bounded schema v1; unknown schema/flags rejected | unit + C11 | Pass | — | — | — | — |
| 2 | Node/edge/port/output/metadata/depth/resource limits enforced | unit + C11 | Pass | — | — | — | — |
| 3 | Only MODEL/OP(identity,scale_bias)/AGGREGATE(sum) allowed | unit + C11 | Pass | — | — | — | — |
| 4 | Arbitrary op names/executable code rejected | unit + C11 | Pass | — | — | — | — |
| 5 | Exact model/version/variant/manifest digest pin required | unit + C11 | Pass | — | — | — | — |
| 6 | Untrusted model fact rejected EF_UNTRUSTED | unit + C11 | Pass | — | — | — | — |
| 7 | Incompatible model fact rejected EF_NOT_SUPPORTED | unit + C11 | Pass | — | — | — | — |
| 8 | Stale/capability-mismatch model fact rejected EF_STALE | unit + C11 | Pass | — | — | — | — |
| 9 | No compile-time model load/session/reservation/M5 submission | unit + C11 | Pass | — | — | — | — |
| 10 | Deterministic plan digest; metadata/snapshot change => new digest | unit + C11 | Pass | — | — | — | — |
| 11 | Duplicate node/port/edge, missing ref/port, invalid output rejected | unit + C11 | Pass | — | — | — | — |
| 12 | Type/shape mismatch rejected; no implicit coercion | unit + C11 | Pass | — | — | — | — |
| 13 | Cycle detection with witness before scheduling | unit + C11 | Pass | — | — | — | — |
| 14 | 500 fuzzed invalid mutations rejected safely | unit/gate | Pass | — | — | — | — |
| 15 | Fan-out buffer valid until last consumer; exact-once release | unit | Pass | — | — | — | — |
| 16 | Double/underflow release rejected | unit | Pass | — | — | — | — |
| 17 | Live intermediate bytes/count budget bounded EF_QUOTA | unit | Pass | — | — | — | — |
| 18 | Terminal output take-once; survives teardown until caller release | unit + C11 | Pass | — | — | — | — |
| 19 | Declared-port-order aggregation independent of completion order | unit | Pass | — | — | — | — |
| 20 | Conditional true/false selection; unselected branch skipped | unit + C11 | Pass | — | — | — | — |
| 21 | Predicate type error fails explicitly | unit + C11 | Pass | — | — | — | — |
| 22 | All outputs skipped => run SKIPPED, no output | unit | Pass | — | — | — | — |
| 23 | Fail-fast cancels active/queued, skips pending, run FAILED | unit | Pass | — | — | — | — |
| 24 | Allow-independent finishes branch; run FAILED, no outputs | unit | Pass | — | — | — | — |
| 25 | Tolerate => PARTIAL_SUCCESS only with independent output | unit | Pass | — | — | — | — |
| 26 | Selected branch failure => merge skipped, run FAILED (not partial) | unit | Pass | — | — | — | — |
| 27 | No automatic retries/silent model variant change | unit | Pass | — | — | — | — |
| 28 | Every node submitted through single M5 scheduler seam; no graph threads | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 29 | Real M5 worker thread != coordinator caller thread | unit | Pass | — | — | — | — |
| 30 | Bounded in-flight submissions <= max_inflight_nodes | unit | Pass | — | — | — | — |
| 31 | Scheduler rejection handled with terminal failure + propagation | unit | Pass | — | — | — | — |
| 32 | Stale/duplicate completion ignored without state mutation | unit | Pass | — | — | — | — |
| 33 | Pre-expired deadline submits no tasks; active deadline cancels + DEADLINE_EXCEEDED | unit + C11 | Pass | — | — | — | — |
| 34 | Cancellation queued immediate; running pending until boundary; output discarded | unit | Pass | Unverified | Unverified | Unverified | Unverified |
| 35 | Real TinyCNN model node through M5 workers + M4 session parity | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 36 | Public headers runtime-neutral; ABI 92/92; ctest 59/59 | gate | Pass | — | — | — | — |
| 37 | Negative controls detected (cycle bypass, early release, second scheduler) | gate | Pass | — | — | — | — |
| 38 | Privacy: evidence has IDs/digests only, no raw inputs/outputs | gate | Pass | — | — | — | — |
| 39 | Physical Android/iOS graph execution/scheduling/memory | not executed | Unverified | Unverified | Unverified | — | — |
| 40 | Android emulator / iOS simulator graph behavior | not executed | Unverified | — | — | Unverified | Unverified |
| 41 | Device performance, deadline precision, jetsam/OOM | host only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 42 | Cross-class starvation freedom under continuous higher-class load | M5 policy v1 bound | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
| 43 | Native kernel interruption on in-flight cancel | M3 reports unsupported | Unverified | Unverified | Unverified | Unverified | Unverified |
| 44 | General media graph, streaming, Airflow-like, arbitrary plugins | not in M6 boundary | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 45 | Dynamic shapes, multi-artifact model nodes, retries, M7 trace schema, M8 contracts, mobile facade | future/out of scope | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
