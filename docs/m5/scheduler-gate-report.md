# M5 Scheduler and Admission Release Gate Report

**Gate:** M5 — Scheduler and Admission (host/core + additive public C ABI slice)
**Policy / decision:** ADR-0022 · **Evidence:** `docs/evidence/m5/scheduler-gate.json`,
`docs/evidence/m5/m5-conformance.log`
**Matrix:** `docs/m5/scheduler-gate-matrix.md` · **Owner / reviewer:** Harsimranjit Singh (repository owner)
**Date:** 2026-12-22 · **Branch:** `main` (merged from `m5-scheduler-admission`)

## 1. Outcome

**Host arm64 gate: PASS** for the implemented M5 scope. Required conformance
cases **4 / 4 PASS**; required negative controls **4 / 4 DETECTED**; unit suite
pass (`EdgeFlowSchedulerUnitTest`, replay trace SHA-256 in metrics); full host
`ctest` **57 / 57**; public ABI inventory **88 / 88** (M0 21 + M1 26 + M2 10 +
M3 6 + M4 16 + M5 9 additive functions); public headers runtime-neutral; log
privacy scan pass. **Unverified:** physical Android/iOS/emulator/simulator
scheduler behavior, device deadline precision/performance/jetsam, cross-class
starvation freedom, exact OS memory control, OOM prevention.

## 2. Evaluated tuple

| Item | Value |
|---|---|
| Source revision | `source_revision.commit` in `docs/evidence/m5/scheduler-gate.json` (`dirty` false required) |
| Platform | macOS arm64 host only |
| Public ABI | ABI v1 additive; 9 `ef_scheduler_*` exports + task flag macro; total inventory 88; no existing symbol/signature/struct changed |
| Policy | `EF_SCHEDULER_POLICY_VERSION = 1`; strict class bands BACKGROUND 0 / INTERACTIVE 100 / SYSTEM 200; priority 0..31; class ceiling base+63; capped within-class aging |
| Runtime | ExecuTorch 1.5.0+985c1cec host Debug via M4 sessions |
| Model | tinycnn.pte sha256 `b1b35f77…8c3`, 26,024 B, v1 fixture; golden parity max abs error **2.23517418e-08** (atol 1e-5 / rtol 1e-4) |
| Queue/worker bounds | worker_count 1..16; per-class queues 1..1024; gate test config worker 1..2 with small caps |
| Accounting | M4 manager budget 100000/safety 10000 => effective 90000 in conformance; task reservations via M4 `ResourceGovernor`; estimates only |
| Replay trace | `metrics.replay_trace_sha256` from deterministic policy replay; identical replay asserted |
| Hashes | `artifacts` map in `docs/evidence/m5/scheduler-gate.json` |

## 3. Matrix summary

All executed rows Pass on host arm64; unexecuted target/device rows remain
Unverified/not claimed — see `docs/m5/scheduler-gate-matrix.md`.

## 4. Permitted product statements (bounded)

* On host arm64, EdgeFlow M5 policy v1 produces deterministic admission
  decisions/outcomes/reasons for identical descriptor/snapshot/config; fixed
  replay trace replays identically and its SHA-256 is recorded.
* Per-class queues are bounded and priority ordering is deterministic:
  strict class bands, priority+within-class capped aging, FIFO tie-break;
  saturation and expiry are explicit (`EF_QUOTA`/`QUEUE_FULL`/`DEADLINE_*`).
* M5 requests task resource reservations from the M4 resource governor before
  queue/dispatch, rejects oversize/budget exhaustion with `EF_QUOTA` and safe
  victim hints only, and releases reservations exactly once.
* M5 owns a fixed worker set (1..16), cancels queued tasks immediately,
  reports unsupported in-flight cancellation as pending until the safe
  boundary and discards cancelled output; real TinyCNN session tasks execute
  through M4 sessions with golden parity.

Statements **not** permitted: "verified on Android/iOS/emulators", "guarantees
OOM prevention or exact RSS/GPU memory", "starvation-free across classes",
"interrupts native kernels", "adaptive/learned scheduler", "mobile facade
scheduling exists", or "M6 graph support exists yet".

## 5. Remaining risks / follow-ups

1. **Device evidence Unverified** — no Android device attached; iOS/mobile
   scheduler behavior, deadline precision, performance overhead and OS
   kill/jetsam events remain unmeasured/not claimed.
2. **Cross-class starvation bound** — strict class precedence guarantees
   interactive work is never blocked behind background work; continuous
   higher-class load can defer lower classes. Aging protects within-class
   starvation only (documented policy v1 bound).
3. **Native cancellation unsupported** — ExecuTorch adapter reports no
   cooperative cancel; in-flight cancel is pending until completion and output
   is discarded; no kernel interruption is claimed.
4. **Accounting estimates** — task resource_bytes plus M4 session lease working
   set are estimated EdgeFlow accounting; not RSS/GPU memory equality.
5. **Fixed worker shutdown** — destroying scheduler joins workers and may wait
   for an unsupported running task to finish naturally; no orphan worker kill.
6. **Policy v1 only** — no learned/adaptive policy, no deadline-reservation
   integration beyond conservative feasibility check, queue wait estimate not
   manufactured from unsupported data.
7. **Mobile facade gap** — M1–M5 C ABI remains unexposed through
   `@edgeflow/react-native`/Android/iOS facades.
8. **M6 handoff** — single scheduler contract is ready for graph node
   submission; M6 must not create per-graph threads and must keep raw inputs/
   outputs out of evidence.
