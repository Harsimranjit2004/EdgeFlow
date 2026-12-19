# W0 A06 — Process Teardown and Lifecycle

**State:** `done`

A run that leaks only shows up at teardown. This assignment makes teardown observable and states exactly
what the observation proves.

## What exists

| Gate | What it does | Where |
|---|---|---|
| Native lifecycle smoke | three fresh processes, initialize → run → destroy | `NativeLifecycleSmoke` (CTest) |
| Extended stress | N fresh processes, configurable | `scripts/run_lifecycle_stress.py --iterations` |

## Acceptance criteria

- [x] The default CTest run includes a lifecycle smoke, so teardown is gated by every build
- [x] The stress harness takes an iteration count instead of hard-coding one
- [x] The harness states its own limit: fresh process per cycle, so it checks cleanup on teardown, **not**
      same-process leak accumulation
- [x] RSS growth alone is not treated as proof of a leak

## Evidence

`NativeLifecycleSmoke` passes in the default suite. A 50-cycle run reports `Completed 50/50 lifecycle
cycles` followed by the script's own caveat: "Each cycle used a fresh process; this checks cleanup on
process teardown, not same-process leak accumulation."

## Limit

The documented full run is 1,000 cycles; 50 was used here for time. Same-process accumulation is covered
separately by the C ABI lifecycle test (1,000 create/destroy cycles in one process, A06 of W2).

**Next:** W1 — First Inference Pipeline
