# W1 A07 — Lifecycle Stress

**State:** `done`

Does the pipeline survive being started and torn down repeatedly, or does it leak at process exit?

## What runs

| Gate | Cycles | Scope |
|---|---|---|
| `NativeLifecycleSmoke` (CTest) | 3 | every build |
| `scripts/run_lifecycle_stress.py` | configurable, default 1000 | on demand |

## Acceptance criteria

- [x] The smoke is in the default suite, so teardown is gated continuously
- [x] The stress harness is configurable rather than fixed
- [x] A failed cycle stops the run and reports the failing iteration
- [x] The harness states what it does *not* prove

## Evidence

A 50-cycle run reports `Completed 50/50 lifecycle cycles`, followed by the script's caveat: "Each cycle
used a fresh process; this checks cleanup on process teardown, not same-process leak accumulation."

## Limit

Same-process accumulation is covered by the C ABI lifecycle test (1,000 create/destroy cycles, W2 A06).
Neither replaces a leak checker.

**Next:** A08 — Native Sanitizer Lane
