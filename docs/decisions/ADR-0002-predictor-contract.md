# ADR-0002 — Synchronous predictor contract for the public C ABI

**Status:** Accepted
**Date:** 2026-12-13
**Assignments:** W2 A09 (Predictor Interface), consumed by A10
**Prerequisite:** ADR-0001 (buffer ownership)

## Context

`ef_predictor_t` and `HandleType::Predictor` existed as placeholders, `ExecutionInterface` existed as
an internal seam, and nothing connected them. A09 had to answer ten questions before a signature could
be frozen, because a predictor is the first public verb that carries data: whatever contract it exposes
will be copied by A10 for runs and by every language binding afterwards.

There is no model catalog, no artifact lifecycle and no runtime adapter in M0. The only execution
implementations available are test fixtures. That constraint shapes decision 1 more than any other.

## Decisions

| # | §15 question | Decision | Why |
|---|---|---|---|
| 1 | What selects the execution implementation? | A **private, name-keyed executor factory registry owned by `Engine`**; the public create takes `const char* model_name` | No catalog exists yet. A name is the smallest stable selector, and the factory stays on the private side of the ABI |
| 2 | Is creation tied to an engine handle? | Yes — `ef_predictor_create` requires a live `ef_engine_t*` | The engine owns the factory registry and anchors the lifetime relationship |
| 3 | Does the predictor survive `ef_engine_destroy`? | Yes. It holds a `shared_ptr<Engine>`; releasing the public engine handle blocks *new* creates and leaves existing predictors working | Same rule as buffers in ADR-0001; avoids a "destroy order" requirement on callers |
| 4 | Output representation | `ef_buf_t`, released with `ef_buf_release` | One ownership model across the ABI (ADR-0001) |
| 5 | How are output dtype/rank/shape exposed? | `ef_predictor_input_spec` / `ef_predictor_output_spec` fill an `ef_tensor_desc_t` with `data = NULL` and `data_size = byte count` | The caller must learn the contract before allocating; shape is never inferred from a byte count |
| 6 | Is warm-up public? | Yes: synchronous, idempotent, never predicts. `predict` does **not** require or perform it | Testable, and no hidden first-call cost or throw |
| 7 | Can one predictor be called concurrently? | Yes, and calls are **serialized by a mutex inside the predictor** | `ExecutionInterface` promises no thread safety; serialization is not a queue and needs no worker |
| 8 | If the executor is not thread-safe? | Covered by 7 — the caller never has to know | Keeps the contract true for every adapter |
| 9 | Destroy during an active call? | Safe: the C layer holds a strong reference for the duration, so the object outlives the call | Same acquisition pattern as engines and buffers |
| 10 | Status values | Table below — existing enum only, no new codes | A03 owns the taxonomy |

### Status mapping

| Condition | Status |
|---|---|
| null out-pointer, null `model_name`, empty name, null/incompatible input descriptor | `EF_INVALID_ARGUMENT` |
| null, stale, foreign or wrong-type handle | `EF_INVALID_HANDLE` |
| name with no registered factory | `EF_NOT_FOUND` |
| executor throws `std::invalid_argument` / `std::bad_alloc` / anything else | `EF_INVALID_ARGUMENT` / `EF_OUT_OF_MEMORY` / `EF_INTERNAL_ERROR` (via `error::boundary`) |
| executor returns null output, or the wrong output byte count | `EF_RUNTIME_ERROR` |
| spec query with undersized struct / unknown version | `EF_INVALID_ARGUMENT` / `EF_NOT_SUPPORTED` |

Expected failures are returned as statuses by `Predictor::predict`; only genuine executor exceptions
propagate and are translated by the boundary. That is why `EF_RUNTIME_ERROR` is reachable at all —
`error::boundary` never produces it.

## Consequences

- A model name is a **process-local** selector, not an artifact identity. Installing a model, versioning
  it and resolving it belongs to M1; when that arrives, `model_name` gains resolution behind the same
  signature, and adapters register themselves instead of tests.
- Fixed shapes only. There is no dynamic-shape support, no dtype conversion, and no implicit reshape.
  A mismatch is an error, not a coercion.
- One input, one output — the shape of `ExecutionInterface`. Multi-input/multi-output arrives with the
  contract layer in M8.
- Serializing calls means a predictor is a throughput ceiling of one call at a time. That is correct for
  M0 and must be revisited when sessions and pools exist (M4).
- A10 must reuse `Predictor`, `tensor_specs_match`, the registry trio and the status table rather than
  inventing a run-specific variant.

## Where each decision is enforced

| Decision | Code | Test |
|---|---|---|
| Name → factory, private | `Engine::register_executor` / `create_executor` (`core/src/engine/engine.{h,cpp}`) | `EdgeFlowPredictorUnitTest`, `EdgeFlowPredictorAbiTest` case 7 |
| Predictor retains the engine | `const std::shared_ptr<Engine> engine_` | ABI case 32 (predict after `ef_engine_destroy`) |
| Output is `ef_buf_t` | `ef_predictor_predict` → `register_buffer` | ABI cases 17–21 |
| Contract is queryable, no data pointer | `fill_spec` in `core/src/api/c_api_predictor.cpp` | ABI cases 9–13 |
| Warm idempotent, never predicts | `Predictor::warm` (`warmed_` under the mutex) | unit test: `warm_calls() == 1`; cold predict leaves `warm_calls() == 0` |
| Concurrent calls serialized | `execution_mutex_` | unit test: 4 threads × 200 calls, distinct correct outputs |
| Destroy during a call is safe | `acquire_predictor` returns a strong reference | registry tests; pattern shared with buffers |
| No exception crosses the ABI | `error::boundary` on all six entry points | ABI cases 24–26 |
| No run handle, no queue | no such code exists in the diff | review |

## Validation record

Toolchain: Apple clang 21.0.0 (arm64-apple-darwin25.6.0), CMake 4.3.2, macOS 26.6.2, Ninja.

```bash
ctest --test-dir build          -R EdgeFlow   # Debug
ctest --test-dir build-release  -R EdgeFlow   # Release
ctest --test-dir build-sanitize -R EdgeFlow   # ASan + UBSan
ctest --test-dir build-tsan     -R EdgeFlow   # TSan
```

Result: **16/16 passing in all four lanes** (14 from A08 plus `EdgeFlowPredictorUnitTest` and
`EdgeFlowPredictorAbiTest`).

Exported surface:

```
_ef_predictor_create   _ef_predictor_destroy   _ef_predictor_input_spec
_ef_predictor_output_spec   _ef_predictor_predict   _ef_predictor_warm
```

…and no non-`_ef_` exported symbols. Sanitizer scope is the library and tests; the prebuilt ExecuTorch
archives are not instrumented.

## Alternatives rejected

1. **Public creation from a descriptor struct** (`ef_predictor_spec_t` with providers, versions,
   policies). Rejected: nothing in M0 can honour those fields, and a public struct is the hardest thing
   to change later.
2. **Returning a result struct with an inline buffer view.** Rejected: it would define a second output
   lifetime alongside ADR-0001's.
3. **Requiring `warm()` before `predict()`.** Rejected: it adds a state machine the assignment
   explicitly does not want, and makes the common path fail for an avoidable reason.
4. **Requiring the caller to serialize concurrent calls.** Rejected: it pushes an adapter limitation
   into every application.
5. **Creating an `ef_run_t` for a synchronous result.** Rejected: A10 owns run lifecycle; a "completed
   run" shortcut would freeze the wrong shape.

## Follow-ups

- A10: `ef_run_*` over the same predictor, reusing `tensor_specs_match` and the status table.
- M1: `model_name` resolution moves from "registered factory" to artifact/version resolution behind the
  same signature.
- M3: adapters register themselves through `Engine::register_executor`; the C ABI does not change.
- A12: fold the predictor cases into the conformance suite's negative matrix.
