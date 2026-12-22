# M7 Observability Compatibility / Invariant Matrix

**Policy:** ADR-0024 · **Evidence:** `docs/evidence/m7/telemetry-gate.json`, `docs/evidence/m7/m7-conformance.log`
**Executed platform:** macOS arm64 host, ExecuTorch 1.5.0+985c1cec Debug, M5 policy v1
**Golden tolerance:** atol 1e-5 / rtol 1e-4 (TinyCNN under telemetry) · **Observed:** 1.1920929e-07

Status: **Pass** (executed on declared host tuple), **Unverified** (not executed/not claimed), **Not claimed**, **Out of scope**.

| # | Requirement | Evidence | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|---|
| 1 | Closed event schema v1 (16 codes, fixed typed fields) | unit + C11 | Pass | — | — | — | — |
| 2 | Unknown schema/event code/flags/enum rejected | unit + C11 | Pass | — | — | — | — |
| 3 | Privacy denylist: paths/emails/whitespace/non-hex/free-form rejected | unit + C11 | Pass | — | — | — | — |
| 4 | No raw input/output/tensor/prompt/embedding/secret/user fields exist | schema + validator | Pass | — | — | — | — |
| 5 | Disabled default; disabled emit/hooks early return; zero report | unit + C11 | Pass | — | — | — | — |
| 6 | Bounded ring 16..1024; overwrite-oldest with overflow counter | unit + C11 | Pass | — | — | — | — |
| 7 | Deterministic 1/N sampling for NODE_START only; sampled loss counted | unit | Pass | — | — | — | — |
| 8 | Invalid events dropped without storage; invalid counter visible | unit + C11 | Pass | — | — | — | — |
| 9 | Snapshot read-only, bounded, oldest->newest, filters, partial/incomplete | unit + C11 | Pass | — | — | — | — |
| 10 | Queue wait vs cold/warm service vs load vs pipeline hists separated | unit + C11 | Pass | — | — | — | — |
| 11 | Histogram bucket bounds/counts/overflow/min/max/total | unit + C11 | Pass | — | — | — | — |
| 12 | p50/p95 conservative upper bounds only at >=20 samples; small warning | unit + C11 | Pass | — | — | — | — |
| 13 | Measured vs estimated vs unknown provenance preserved | unit + C11 | Pass | — | — | — | — |
| 14 | Backend unknown vs observed counted; configured not treated observed | unit + C11 | Pass | — | — | — | — |
| 15 | Drop/overflow/sampled counts visible in report/hists | unit + C11 | Pass | — | — | — | — |
| 16 | Export off by default (`EF_NOT_SUPPORTED`) | unit + C11 | Pass | — | — | — | — |
| 17 | Export batch bound, rate limit EF_BUSY, buffer-too-small EF_QUOTA | unit + C11 | Pass | — | — | — | — |
| 18 | Export revalidates per record; closed key=value lines only | unit + C11 | Pass | — | — | — | — |
| 19 | Export missed/overwritten records counted; no retry queue | unit + C11 | Pass | — | — | — | — |
| 20 | One-way hooks; no callbacks into owners; emit outside owner locks | design + tests | Pass | — | — | — | — |
| 21 | M4 session open/load/execute/cold-warm/close/quarantine events | C11 real TinyCNN | Pass | Unverified | Unverified | Unverified | Unverified |
| 22 | M4 memory-pressure eviction + resource pressure events/reason | C11 real manager | Pass | Unverified | Unverified | Unverified | Unverified |
| 23 | M5 admission decision accept/reject outcome/reason + resource estimate | unit + C11 | Pass | — | — | — | — |
| 24 | M5 task start/complete/cancel with queue wait/service/cancel status | unit + C11 | Pass | — | — | — | — |
| 25 | M6 run/node start/end with state/status/reason/output metadata | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 26 | Run->node->task->session parent-span correlation by run/trace IDs | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 27 | Real TinyCNN graph parity under telemetry | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 28 | Failure/deadline traces via public API | unit + C11 | Pass | — | — | — | — |
| 29 | Run inspection detects missing start/end and partial evidence | unit + C11 | Pass | — | — | — | — |
| 30 | Inspector shows provenance/backend/evictions/runs/export flags | unit + C11 | Pass | — | — | — | — |
| 31 | Paired disabled/enabled overhead measured with documented method | unit + gate metrics | Pass | Unverified | Unverified | Unverified | Unverified |
| 32 | Telemetry failures/drops never alter execution outcome | all suites | Pass | — | — | — | — |
| 33 | Public headers runtime-neutral; ABI 101/101; ctest 61/61 | gate | Pass | — | — | — | — |
| 34 | Privacy-safe evidence (IDs/digests/timings only, no payloads) | gate + scan | Pass | — | — | — | — |
| 35 | Physical Android/iOS telemetry overhead/retention/performance | not executed | Unverified | Unverified | Unverified | — | — |
| 36 | Android emulator / iOS simulator telemetry | not executed | Unverified | — | — | Unverified | Unverified |
| 37 | Release/sanitizer overhead and device jetsam/OOM behavior | host Debug only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 38 | M9 fallback/retry telemetry scenarios | fallback not implemented | Unverified | Unverified | Unverified | Unverified | Unverified |
| 39 | Network/cloud export transport, consent UI, analytics | out of scope | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 40 | Production inspector UI, mobile diagnostics facade, M14 packaging | out of scope | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 41 | Exact OS memory/OOM prevention; cross-class starvation; kernel cancel | inherited bounds | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
