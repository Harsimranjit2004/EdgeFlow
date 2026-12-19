# ADR-0003 — Run lifecycle and asynchronous submission

**Status:** Accepted
**Date:** 2026-12-14
**Assignments:** W2 A10 (Run and Execution Interface), consumed by A12
**Prerequisite:** ADR-0002 (predictor contract)

## Context

A09 shipped a synchronous `ef_predictor_predict`. A10 has to add a handle whose completion can be
observed from another thread, without turning the predictor into a queue and without pretending to be
a scheduler. The upstream A10 material proposes `ef_predictor_predict(..., ef_run_t**)`, which collides
with the already-exported synchronous function — C has no overloads.

## Decisions

| # | Question | Decision | Why |
|---|---|---|---|
| 1 | Submit name | `ef_predictor_submit`; `ef_predictor_predict` stays synchronous | A09's ABI is exported, documented and tested; renaming it buys nothing and breaks callers |
| 2 | Result shape | one `ef_buf_t*` per call | M0 is single-input/single-output; a multi-output struct would be frozen before the contract layer exists (M8) |
| 3 | Dispatch owner | **Engine owns a lazily created dispatcher** (one worker, bounded FIFO) | Lazily, so an engine that never submits starts no thread; the engine already owns the executor factories |
| 4 | Queue capacity | 32 tasks; overflow → `EF_RESOURCE_EXHAUSTED` | Bounded and observable; no silent drops |
| 5 | After shutdown | `EF_INVALID_STATE` | The engine exists but can no longer accept work |
| 6 | Cancellation precedence | first terminal transition wins; a cancel observed before publication discards the output | Deterministic and testable, and it never fabricates a success |
| 7 | `TimedOut` state | **not in the public enum, not in the internal enum** | No execution deadline exists in this build; a state that can never be observed is a false contract |
| 8 | Wait semantics | timeout returns `EF_TIMEOUT` and leaves the run untouched | "The caller stopped waiting" is not "the run timed out" |
| 9 | Result lifetime | each `ef_run_result` call creates a new buffer token over the same immutable bytes | Releasing one handle cannot invalidate another; fits ADR-0001 without a retain count |
| 10 | Release | `ef_run_release` never blocks; the worker holds its own strong reference | A caller must never be able to deadlock on a native inference |
| 11 | Engine destruction | drains the queue, then joins the worker | An engine cannot be destroyed while its dispatcher may still call into a predictor |

## Cancellation does not interrupt

`ef_run_cancel` records intent. A queued run becomes `CANCELLED` immediately and the worker skips it.
A running run keeps executing — the adapter may be deep inside a native call — and its output is
discarded when it returns. The public header says this plainly; a binding that promises "cancel stops
the model" would be lying.

## Consequences

- One worker per engine means submissions serialize. That is deliberate for M0: throughput work belongs
  to the scheduler milestone (M5), and a thread pool invented here would be thrown away.
- Because a queued task holds `shared_ptr<Predictor>`, which holds `shared_ptr<Engine>`, an engine with
  in-flight work cannot reach its destructor. Engine shutdown therefore drains rather than aborts.
- A submission copies the input before returning, so `ef_predictor_submit` costs one copy per call. The
  alternative — retaining caller memory — is exactly the bug ADR-0001 exists to prevent.
- A12 owns the aggregate conformance story; A10 only has to leave every state and status reachable.

## Where each decision is enforced

| Decision | Code | Test |
|---|---|---|
| Distinct submit verb | `core/src/api/c_api_run.cpp` | `EdgeFlowRunAbiTest` |
| Bounded FIFO, one worker | `core/src/execution/execution_dispatcher.{h,cpp}` | `EdgeFlowRunUnitTest` (Full at capacity, cancel-while-queued) |
| Lazy dispatcher, joined by engine | `Engine::dispatcher`, `~Engine` | `EdgeFlowRunUnitTest` |
| First terminal wins | `Run::complete` / `Run::fail` / `request_cancel` | unit test: 200-iteration completion-vs-cancel race |
| Terminal states immutable | transition guards | unit test: complete/fail/cancel after terminal |
| Wait timeout mutates nothing | `ef_run_wait` | ABI test case comments + unit test `wait_for` |
| Fresh token per result | `ef_run_result` | ABI test: two handles, release one, the other still reads |
| Release never blocks | `release_run` | ABI test: submit → release immediately → next submission still completes |
| Engine drains on destruction | `~Engine` → `shutdown_and_join` | unit test: shutdown joins after queued work |
| No fake `TimedOut` | absent from both enums | absent by construction |

## Validation record

Apple clang 21.0.0, CMake 4.3.2, macOS 26.6.2, Ninja. **21/21** tests in Debug, Release, ASan+UBSan and
TSan. Exports added: `_ef_predictor_submit`, `_ef_run_poll`, `_ef_run_wait`, `_ef_run_cancel`,
`_ef_run_result`, `_ef_run_release`; no non-`_ef_` symbols.

TSan is the lane that matters here: it exercises the submit/cancel/complete races and dispatcher
shutdown, which are the first concurrent code paths in the library.

## Alternatives rejected

1. **Rename `ef_predictor_predict` to `ef_predictor_submit`.** Breaks A09 and its documentation for a
   cosmetic win.
2. **Synchronous-only "run" that is always Completed.** The run state machine would be theatre; the
   upstream material explicitly forbids it.
3. **Thread-per-submission.** Detached threads make unload and engine destruction unsafe.
4. **Process-wide dispatcher singleton.** Acceptable per the upstream note, but it makes engine shutdown
   semantics global and untestable in isolation.
5. **Counting retains on a single result handle.** A new token per call is simpler and matches A08.

## Follow-ups

- M5 replaces the single worker with real scheduling and admission; the run contract does not change.
- If per-run deadlines arrive, add `TimedOut`/`EF_RUN_TIMED_OUT` append-only and implement the worker-side
  policy — not before.
- A12 folds the negative matrix over these six verbs.
