# ADR-0011 — Cross-platform boundary and lifecycle contract (W7-A01)

**Status:** accepted · **Date:** 2026-12-20 · **Scope:** M0 / W7 — Mobile Device Integration
**Assignment:** W7-A01 — Cross-Platform Boundary and Lifecycle

## Context

Mobile applications reach EdgeFlow only through the public C ABI frozen in W2: **21 `EF_API` functions**
in `core/include/edgeflow/*.h`. `bindings/android`, `bindings/ios` and `bindings/react-native` exist as
empty placeholders; no Kotlin, Swift, Objective-C++, TypeScript, Gradle or Xcode project exists. The
research manuals prefer thin Kotlin/JNI, Swift/Objective-C++ and TypeScript/JSI facades but leave
package, minimum-OS and module-mechanism choices open.

This ADR freezes the boundary contract — handles, buffers, threads, errors, shutdown — before any
mobile code is written. It adds no public header, no exported symbol and no new `ef_status_t`. Every
platform-specific choice is **proposed** until pinned in W7-A02…A04.

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | The boundary is exactly the 21 approved functions. `docs/mobile/abi-inventory.txt` lists them; `scripts/check_public_abi.py` (CTest `MobileAbiInventoryTest`) fails when the inventory and `EF_API` declarations diverge. W7 adds no C export | No invented function names; drift between docs and headers is a test failure |
| D2 | Facades are transport, typing and platform lifetime only. They create no registries, schedulers, resource policies or compatibility logic; all policy stays in `core` | One SDK policy, not one per language |
| D3 | Handles (`ef_engine_t*`, `ef_predictor_t*`, `ef_run_t*`, `ef_buf_t*`) are opaque tokens owned by exactly one closeable wrapper. Wrappers are non-copyable at the ownership level (or reference-counted with a single native release); **garbage collection/finalizers are never the only cleanup**; no raw native pointer is exposed to Kotlin, Swift, or JavaScript | Exactly-once release; a copied wrapper cannot duplicate release rights |
| D4 | Close is idempotent and safe: after close, facade methods reject locally without calling the native function; the native destroy/release functions treat NULL as a no-op and reject stale/foreign tokens with `EF_INVALID_HANDLE` (never dereferenced). Facades never reuse a released handle | Stale-handle safety is already guaranteed by core; wrappers must not defeat it |
| D5 | **Input bytes** are copied by the facade into a call-scoped native buffer (or a pinned language buffer valid for the call) and are never retained after the call returns. Core additionally copies input bytes into EdgeFlow-owned storage before execution (`ef_predictor_predict` contract) | Borrowed-for-the-call input (ADR-0001); no pointer escapes the facade call |
| D6 | **Output bytes**: `ef_buf_t*` is caller-owned until `ef_buf_release`. The facade copies the bytes into a language-owned array (`ByteArray`, `Data`, `Uint8Array`) inside the same call, then releases the buffer exactly once. M0 facade APIs return **copied** arrays, not native buffer handles | Output cannot dangle after release or engine teardown; no native memory handle crosses into managed code |
| D7 | **Async path**: `ef_predictor_submit` → (worker thread) `ef_run_wait` or `ef_run_poll` loop → `ef_run_result` → copy bytes → `ef_buf_release` → `ef_run_release`. The C ABI has **no callbacks**; completion delivery (Kotlin continuation/executor, Swift continuation/main actor, JS promise resolution on the JS thread) is a proposed facade mechanism recorded per platform in A02–A04 | `ef_run.h` explicitly says not to call `ef_run_wait` on a UI/JS thread; a binding turns completion into a callback/future |
| D8 | **Threading**: engine create, predictor create, `ef_predictor_warm`, `ef_predictor_predict`, `ef_run_wait` and the submit→wait→result pipeline run on a worker queue/thread, never on a UI thread, main actor, or JS thread. Stateless or non-blocking calls allowed on any thread: `ef_abi_version`, `ef_version`, `ef_status_string`, `ef_last_error_message`, `ef_predictor_input_spec`, `ef_predictor_output_spec`, `ef_run_poll`, `ef_run_cancel`, `ef_run_release`, `ef_buf_release`, `ef_buf_data`, `ef_buf_create`, `ef_engine_destroy`, `ef_predictor_destroy`, `ef_predictor_submit` | No blocking work on UI/JS threads; core's single-worker dispatcher is not duplicated in bindings |
| D9 | **Error mapping**: each `ef_status_t` maps to a typed platform error carrying the numeric status, `ef_status_string(status)` and a copy of `ef_last_error_message()` fetched immediately on the same thread before any further EdgeFlow call (the message is thread-local and cleared on the next call entry / on success). No exception crosses the `extern "C"` boundary. Kotlin returns a sealed result/throws typed exception; Swift throws a typed `Error`; JS rejects the promise with a typed error | Actionable messages without leaking native pointers or stale thread-local state |
| D10 | **Shutdown order**: (1) mark wrapper closed and reject new operations locally, (2) request cancellation for owned runs (`ef_run_cancel`) and drain/await per core semantics, (3) release owned buffers and runs, (4) destroy predictor(s), (5) destroy engine, (6) native library unload only when no wrapper remains (process teardown). Blocks/global state are never reset by a binding | Owners release what they own, in the reverse order of creation |
| D11 | **Proposed vs approved**: approved = the 21 C functions, their documented statuses and handle semantics. Proposed = package ids, module/class/function names, minSdk/targetSdk, NDK/CMake versions, ABI filters, Xcode/deployment target, SwiftPM/XCFramework layout, RN/Expo version, New Architecture, TurboModule/JSI mechanism, development builds vs Expo Go | Every absent file/interface is labelled proposed until its assignment pins it |
| D12 | **Evidence columns are never merged**: host contract (mock/fake executor + real C ABI), simulator/emulator, physical device. Host success does not prove mobile compile/link; emulator/simulator success does not prove device memory/thermal/backend behaviour. The physical-device column is currently empty and marked **unverified** | Honest platform evidence |

## Approved ABI inventory — per-function contract (21 functions)

| Function | Caller thread in facade | Native execution | Ownership / notes |
|---|---|---|---|
| `ef_abi_version` | any | none | returns ABI version; no handles |
| `ef_version` | any | none | static version string |
| `ef_engine_create` | worker | allocates engine | `*out_engine` caller-owned handle; close with `ef_engine_destroy`; errors `EF_INVALID_ARGUMENT`/`EF_INTERNAL_ERROR` |
| `ef_engine_destroy` | any | releases reference | NULL no-op; stale token never dereferenced |
| `ef_predictor_create` | worker | resolves/creates executor | `*out_predictor` caller-owned; `EF_NOT_FOUND` for unknown model name; model loading may block |
| `ef_predictor_warm` | worker | runs warm-up | borrowed predictor handle; idempotent |
| `ef_predictor_input_spec` | any | metadata only | fills `ef_tensor_desc_t` (caller sets `struct_size`/`struct_version`) |
| `ef_predictor_output_spec` | any | metadata only | same rules as input spec |
| `ef_predictor_predict` | worker | synchronous execution on calling thread | input borrowed for the call, copied by core; `*out_buf` new caller-owned `ef_buf_t*`; nothing published on failure |
| `ef_predictor_destroy` | any | releases reference | NULL no-op; in-flight synchronous call keeps object alive |
| `ef_predictor_submit` | any (non-blocking enqueue) | worker queue | copies input bytes; `*out_run` caller-owned (close with `ef_run_release`); `EF_RESOURCE_EXHAUSTED` queue full; `EF_INVALID_STATE` shutting down |
| `ef_run_poll` | any | none | reads state without blocking |
| `ef_run_wait` | **worker only** | blocks calling thread | timeout 0 = poll; expiry → `EF_TIMEOUT`, state unchanged; returns `EF_OK`/`EF_RUNTIME_ERROR`/`EF_CANCELLED` |
| `ef_run_cancel` | any | non-blocking request | cancel is a request; completed/failed run → `EF_INVALID_STATE` |
| `ef_run_result` | any after completion | none | new independent `ef_buf_t*` handle, release with `ef_buf_release`; not finished → `EF_INVALID_STATE` |
| `ef_run_release` | any | non-blocking | NULL no-op; buffers already handed out stay valid |
| `ef_buf_create` | any | copies bytes | `*out_buf` caller-owned handle |
| `ef_buf_data` | any | none | borrowed view valid until `ef_buf_release`; facade copies immediately (D6) |
| `ef_buf_release` | any | releases handle | NULL no-op |
| `ef_status_string` | any | none | static string for a status code |
| `ef_last_error_message` | any | none | thread-local; copy immediately (D9) |

W2 gap review: the engine → predictor → predict → submit/wait/result → buffer → release surface covers
the M0 facade lifecycle completely. Not present (and **not** designed around): progress callbacks,
interrupting an in-flight computation beyond `ef_run_cancel`'s documented request semantics, and
language-level tensor helpers — facades build `ef_tensor_desc_t` themselves from approved declarations.

## Call path and copies

```
app (Kotlin / Swift / TypeScript)
  → thin facade        validate cheap args, dispatch to worker, wrap handles, map errors, copy bytes
    → ef_* C ABI       handles are opaque tokens; borrowed inputs; new-owned outputs
      → core           Engine / Predictor / Run / ExecutionDispatcher / Buffer
        → ExecutionInterface → ExecuTorch adapter (W3)
```

Copies for one prediction: (1) language array → call-scoped native input buffer (facade);
(2) input → EdgeFlow-owned storage inside `ef_predictor_predict`/`ef_predictor_submit` (core);
(3) `ef_buf_t` bytes → language-owned output array before `ef_buf_release` (facade). No native pointer
survives the facade call.

## Worked lifecycle example

UI button → facade engine-create on worker → typed success with closeable engine wrapper (or typed
error with copied message, mapped on the calling thread). Model load / prediction on worker; completion
posted to the documented UI/JS thread. Screen teardown closes the owned predictor/run/buffer/engine
wrappers in D10 order; only the screen's wrappers are released; copying a wrapper object does not
create a second native release right.

## Host contract tests (W7-A01)

- `MobileAbiInventoryTest` (`scripts/check_public_abi.py`): inventory file ↔ `EF_API` header
  declarations, 21 functions, no invented or undocumented names.
- `EdgeFlowMobileBoundaryTest` (`tests/unit/test_mobile_boundary.cpp`, host, mock executor): drives
  the C ABI the way a facade will — engine create/error/clear, predictor create/specs, predict → copy →
  release, submit → wait → result → copy → release, unknown model `EF_NOT_FOUND` with message captured
  before the next call, close idempotence (NULL no-op), stale handle → `EF_INVALID_HANDLE`, and copied
  output still valid after the predictor is destroyed.

## Platform matrix (proposed; evidence columns)

| Platform | Host contract | Simulator/emulator | Physical device |
|---|---|---|---|
| Android (Kotlin/JNI) | pending A02 | pending | **unverified** |
| iOS (Swift) | pending A03 | pending | **unverified** |
| React Native / Expo | pending A04 | pending | **unverified** |

No public header, exported symbol or `ef_status_t` changes. `core/include/edgeflow/` stays untouched.
