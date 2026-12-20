# W5 A06 — Admission Conformance, Concurrency and Pressure

**State:** `done`

Prove the accounting invariants under contention, churn, failing cleanup and pressure step-down, with
hand-checkable 100-unit fixtures.

## Gates

`EdgeFlowResourceConcurrencyTest` (`tests/unit/test_resource_concurrency.cpp`) — linked with
`Threads::Threads`, run in the TSan lane:

| Case | Assertion |
|---|---|
| 20 workers admit 10 against budget 100 | exactly **10** admitted, **10** rejected with `BudgetExhausted*` reasons and no token; pending 100; committed + pending ≤ 100 |
| release 5 tokens, reacquire with 5 workers | all 5 slots reacquired; pending back to 100 throughout; final release leaves 0 |
| 8 threads × 200 reserve/release churn | every observed snapshot stays ≤ 100; final pending 0, committed 0, no outstanding token |
| pressure step-down on live governor | `apply_pressure(50)` → 50, then 10% → 45 (monotone, never increases, never releases existing accounting); admit 30 blocked at 45; after release admit 40 fits; 100% → 0 rejects everything as `Oversize` |
| pinned exclusion under pressure | pinned 90 + unpinned 10: a 15-byte need recommends only the unpinned 10; after pinning it too → `BudgetExhaustedNonEvictable` with no recommendations |

## Commands

```sh
cmake --build build && ctest --test-dir build --output-on-failure     # 39 / 39
ctest --test-dir build -R EdgeFlow                                    # 35 / 35
./build/edgeflow_resource_concurrency_test
for l in build-release build-sanitize build-tsan; do ctest --test-dir $l -R EdgeFlow | tail -1; done
```

## Results (verified)

- `ctest --test-dir build` → **39 / 39** (4 native + 35 EdgeFlow)
- `ctest -R EdgeFlow` → **35 / 35** in `build`, `build-release`, `build-sanitize`, `build-tsan`
- `EdgeFlowResourceConcurrencyTest`:
  `Resource concurrency test passed: contention, release/reacquire, churn, pressure monotonicity, pinned exclusion`

## Limits and assumptions

- Host synthetic accounting only: no OS pressure signal, no physical-device pressure validation — a
  device-pressure run remains **unverified**.
- TSan covers the tested race paths only; it does not make unsupported owner operations safe.
- Accounting is an envelope, not a hard process RSS cap; external app memory, drivers, frameworks,
  fragmentation and runtime scratch are unobservable and covered only by the safety reserve.
- Model/runtime/device assumptions: 100-unit fixtures are synthetic; byte-scale admission against the
  real W3 arenas is not wired into `Engine` (budget configuration is internal in M0).
