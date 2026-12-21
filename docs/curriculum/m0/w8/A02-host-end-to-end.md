# W8 A02 — Host End-to-End Model Run

**State:** `done`

Run a real model through EdgeFlow's own approved API on host, with typed input/output, golden
comparison, structured errors, repeated lifecycle and recorded metrics.

## Deliverables

| Path | Role |
|---|---|
| `tests/conformance/test_m0_e2e_client.c` | C11 client, public headers only; real TinyCNN through real ExecuTorch adapter |
| `tests/unit/test_m0_lifecycle_counters.cpp` | 100-cycle lifecycle reading core handle-registry active counters and retired token bytes |
| `scripts/run_m0_host_e2e.py` | runs both binaries, freezes hashes + revision + metrics into the evidence packet |
| `docs/evidence/w8/host-e2e-evidence.json` | schema `edgeflow-m0-host-e2e-v1` |
| `docs/m0/host-e2e-report.md` | human-readable packet |

CTest: `EdgeFlowM0HostE2eTest` (conformance, required inventory), `EdgeFlowM0LifecycleCountersTest`
(integration, required inventory), both `requires-model;requires-et`.

## Acceptance criteria

- [x] Clean build with recorded compiler/dependency paths, source revision, CTest discovery (46 tests)
- [x] Minimal client uses only public headers (no `core/src`, no ExecuTorch headers)
- [x] Engine/model/predictor created through public operations; typed input validated; real adapter invoked; output read and released in documented order
- [x] Every output element compared to golden (`atol=1e-5`, `rtol=1e-4`); `max_abs_error = 2.235e-08`
- [x] Malformed input (wrong `data_size`, wrong rank), missing model (`EF_NOT_FOUND`), corrupt model → structured errors, no output/predictor published
- [x] 100 repeated create/load/invoke/release/close cycles; active handle counters at baseline every cycle; retired token byte growth recorded
- [x] Metrics recorded: engine create 0.011 ms, cold load 11.582 ms, cold inference 107.986 ms, warm mean 106.568 ms; backend **unknown**
- [x] Standalone runner parity kept side-by-side as reference, not replacement

## Evidence

`ctest --test-dir build -R "EdgeFlowM0HostE2eTest|EdgeFlowM0LifecycleCountersTest"` → 2/2 passed;
`python3 scripts/run_m0_host_e2e.py` → `M0 HOST E2E OK`, packet written.
