# Testing Strategy — EdgeFlow (host-first, device-gated)

The governing rule: **a test that cannot run in CI must be labelled as a device gate and
must not be reported as passing.** This document separates what we can prove on a build
machine from what requires hardware.

## 1. Layers

| Layer | Environment | What it proves | Exists today |
|---|---|---|---|
| L1 unit | host, Python/C++ | pure logic: manifest validation, policy keys, ring-buffer accounting | ✅ 4 suites, 39 tests (`benchmarks/scripts/run_all.py`) |
| L2 fault injection | host | crash mid-install, checksum corruption, factory failure, timeout paths | ✅ registry crash stages; pool factory failure |
| L3 concurrency stress | host, threads + timeout watchdog | leaks, deadlocks, lost wakeups, cap violations | ✅ 200-lease pool stress, 1200-frame producer/consumer |
| L4 property/fuzz | host | accounting identities, monotonicity, encoding | ⬜ next: `produced == delivered+dropped+queued` as a Hypothesis-style property over random interleavings |
| L5 trace replay | host | policy decisions against recorded signal sequences | ⬜ required before any adaptive policy ships |
| L6 integration | host + desktop runtime (ONNX RT CPU) | adapter contracts, cancellation at chunk boundaries | ⬜ blocked: no ORT installed here |
| L7 device functional | Android emulator + 2 physical Android tiers | session creation, real latency, thermal transitions | ⛔ blocked: no adb/SDK in this environment |
| L8 device soak | physical, 20–60 min sustained | thermal throttling, battery drain, jank | ⛔ blocked |

## 2. Mandatory gates before production

**Model lifecycle (Module 01)**
- Kill -9 during install at 3 injection points; reopen; no active pointer to a partial version.
- Corrupted blob on disk → `verify()` must fail closed and refuse activation.
- Downgrade without an explicit override → refused.
- Output-signature change without opt-in → refused.
- Reader thread concurrent with 12 activations → never observes a broken manifest.

**Orchestrator (Module 07)**
- Deadlock: N tasks, capacity 1, all holders release from a watchdog thread; must complete
  within 5 s or fail the build.
- Starvation: background-only flood for 60 s must still complete background tasks
  (aging proof), measured as max wait, not average.
- Cancellation: cancel a root of a 3-level dependency tree → all descendants stop within
  one chunk; slots returned.
- Admission: with `strict`, zero budget overruns under 300-task stress; with
  `best_effort`, overruns are counted and reported, never silent.
- Backpressure: 50 000-frame flood → occupancy ≤ capacity at every sample.

**Adaptive execution (Module 09)**
- Trace replay: recorded traces must produce stable decisions; no switch without dwell.
- Oscillation: synthetic two-state load, 10-minute virtual time → switch count bounded
  (target ≤ 6), no downgrade→upgrade within one window.
- Kill switch: a config flag must pin variant and concurrency, overriding all adaptation.

## 3. Environment matrix

| Dimension | Host CI | Emulator | Low Android | Mid Android | iPhone |
|---|---|---|---|---|---|
| unit + fault | required | — | — | — | — |
| concurrency stress (10k iterations) | required | — | — | — | — |
| cold start (< 300 ms target?) | proxy only | indicative | measured | measured | measured |
| thermal ladder | — | — | 20 min soak | 20 min soak | 20 min soak |
| NPU/GPU contention | — | — | required | required | required |
| battery drain | — | — | 30 min | 30 min | 30 min |

## 4. What the host can never tell you

- Absolute latency. The host numbers here are ~10–100× off any phone and are useful only
  for *relative* comparisons between policies.
- Thermal behaviour, DVFS, big.LITTLE migration, NPU contention, memory bandwidth.
- Whether a runtime accepts a batch dimension, or whether a session can be cancelled
  mid-call.
- Battery cost per inference.

## 5. Failure handling in CI

- Any test that touches wall-clock timing must have a generous absolute timeout and must
  assert a *bound*, never an exact duration.
- Flaky timing tests get a retry budget of 3 and are reported with their observed spread;
  they are never silently skipped.
- A suite that cannot run (missing device) is reported as `BLOCKED` with the reason, not
  as passing.
