# W7 A01 — Cross-Platform Boundary and Lifecycle

**State:** `done`

Freeze how mobile applications reach the shared C ABI and how handles, buffers, threads, errors and
shutdown behave at the boundary, before any platform binding exists.

## Decisions (ADR-0011 D1–D12)

- **Boundary**: exactly the 21 approved `ef_*` functions (`docs/mobile/abi-inventory.txt`); no new C
  export; inventory ↔ header drift fails `MobileAbiInventoryTest`.
- **Facades** translate values/typing/platform lifetime only — no registries, schedulers or policy.
- **Handle ownership**: opaque token owned by one closeable wrapper; no duplicated release rights; GC
  never the only cleanup; no raw pointers in Kotlin/Swift/JS; close is idempotent, stale handles are
  rejected by core with `EF_INVALID_HANDLE` and never dereferenced.
- **Inputs** copied for the call only; core also copies into EdgeFlow storage. **Outputs** copied from
  `ef_buf_data` into a language-owned array before `ef_buf_release` (exactly once).
- **Async**: `ef_predictor_submit` → worker `ef_run_wait`/`ef_run_poll` → `ef_run_result` → copy →
  `ef_run_release`; the C ABI has no callbacks — completion delivery is a proposed per-platform
  mechanism. `ef_run_wait` is never called on UI/JS threads.
- **Threads**: engine create, predictor create, warm, predict and wait run on workers; stateless/
  non-blocking calls may run anywhere.
- **Errors**: typed platform error = status code + `ef_status_string` + copy of
  `ef_last_error_message()` taken immediately on the same thread; no exception crosses `extern "C"`.
- **Shutdown**: reject new locally → cancel owned runs → release buffers/runs → destroy predictors →
  destroy engine → unload library last.
- **Approved vs proposed**: only the 21 functions and their documented semantics are approved; every
  package/OS/SDK/module choice is proposed until A02–A04 pin it.
- **Evidence columns**: host contract / simulator-emulator / physical device stay separate; device
  column currently empty (**unverified**).

## Acceptance criteria

- [x] ADR-0011 with the per-function contract table for all 21 functions (caller thread, native
      execution, ownership, error/cancel notes)
- [x] Approved ABI inventory plus header drift check (`MobileAbiInventoryTest`)
- [x] Host lifecycle contract test (`EdgeFlowMobileBoundaryTest`) with mock executor: engine
      error/message + success clears, predictor create/specs/warm, sync predict → copy → release,
      invalid input rejected, unknown model `EF_NOT_FOUND`, submit → wait → result → copy → release,
      stale run/predictor handles rejected, NULL destroys clear error, copies valid after teardown
- [x] No public header change; 21 `ef_*` exports unchanged
- [x] W2 gap review recorded (no invented APIs; no callback API in the ABI)

## Evidence

- `EdgeFlowMobileBoundaryTest`: `Mobile boundary contract test passed: handles closed once, outputs
  copied, errors mapped, stale handles rejected`
- `MobileAbiInventoryTest`: `Public ABI inventory OK: 21 approved functions match the headers`
- `ctest --test-dir build` → 42 / 42; standalone core → 31 / 31; gate `full` passed

**Next:** W7-A02 — Android Native Integration
