# A10 — Run and Execution Interface

**State:** `done`

Work is asynchronous: submission returns a run handle, and the caller polls, waits, reads the result and
releases. Cancellation is a request, not an interrupt — that distinction is in the header, not implied.

## Deliverables (as shipped)

| Piece | Path | What it does |
|---|---|---|
| Public header | `core/include/edgeflow/ef_run.h` | `ef_predictor_submit`, `ef_run_poll/wait/cancel/result/release`, `ef_run_state_t` |
| Run object | `core/src/run/run.{h,cpp}` | Queued → Running → one terminal state; predicate wait; retained output |
| Dispatcher | `core/src/execution/execution_dispatcher.{h,cpp}` | one worker, bounded FIFO (32), drain-then-join shutdown |
| Engine integration | `core/src/engine/engine.{h,cpp}` | lazily created dispatcher, joined in `~Engine` |
| Registry | `core/src/api/handle_registry.{h,cpp}` | fourth token trio, `HandleType::Run`, strong-ref acquire |
| C ABI | `core/src/api/c_api_run.cpp` | six entry points, all through `error::boundary` |

## Decisions

Recorded in `docs/decisions/ADR-0003-run-lifecycle-contract.md`. The three that shape everything else:
`ef_predictor_submit` is a **distinct verb** (C has no overloads, and `ef_predictor_predict` was already
frozen by A09); the dispatcher is **engine-owned and lazy**, so engines that never submit start no
thread; and there is **no `TimedOut` state** in this build, because a state that can never be observed is
a false contract.

**Divergence from the original sketch on this page.** It listed `ef_input_set_t`, `ef_output_set_t` and
`ef_call_opts_t` with per-call deadlines. Those describe a multi-input, deadline-bearing surface that M0
does not have; shipping them would freeze empty structs. A single input descriptor and one output buffer
is the whole M0 contract.

## Acceptance criteria

- [x] `ef_run_result` before completion returns `EF_INVALID_STATE` and writes nothing
- [x] `ef_run_cancel` is non-blocking and does not claim to interrupt a running native call
- [x] A queued run cancelled before the worker claims it never reaches the predictor
- [x] A wait timeout returns `EF_TIMEOUT` and leaves the run's state untouched
- [x] Each `ef_run_result` call returns an independent buffer handle over the same immutable bytes
- [x] Releasing a run handle mid-flight does not destroy the run; the worker keeps it alive
- [x] Submission copies the input before returning; no caller pointer survives the call
- [x] A handle is published only after the dispatcher accepted the task
- [x] No `ef_run_t` work runs on the submitting thread

## Verification

```bash
cmake --build build && ctest --test-dir build -R EdgeFlow --output-on-failure
```

Closed on 2026-12-14: **21/21** in Debug, Release, ASan+UBSan and TSan. Exports added:
`_ef_predictor_submit`, `_ef_run_poll`, `_ef_run_wait`, `_ef_run_cancel`, `_ef_run_result`,
`_ef_run_release`.

## References

- `docs/decisions/ADR-0003-run-lifecycle-contract.md`
- `docs/reference/architecture/execution-architecture.md`
- `docs/reference/architecture/threading-model.md` §4

**Next:** A11 — ABI Versioning
