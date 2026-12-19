# threading-model.md — which thread, and what it is allowed to block on

Status: **PROPOSED**. Rules are EdgeFlow's; the platform constraints that force them are cited.

The acceptance criterion for this document is narrow and testable: **for every operation EdgeFlow exposes,
there is exactly one row saying whether it may block the calling thread, and if so which threads it may be
called from.** §4 is that table. Anything not in the table is not a public API.

---

## 1. Threads EdgeFlow recognizes

| ID | Thread | Owns | Notes |
|---|---|---|---|
| **T-UI** | Android main thread / iOS main queue / Flutter *platform* thread | `Looper`-bound objects, `UIView`, `Handler`s | Never call core blocking APIs |
| **T-JS** | React Native JS thread | `jsi::Runtime`, all `HostObject` instances | A synchronous host call runs *on* this thread |
| **T-DART** | Flutter UI isolate | Dart heap, widget tree | FFI calls run on the calling isolate's thread |
| **T-CTRL** | Core control thread (one per engine, optional) | engine state machine, admission decisions | Created by core; may be absent (caller-thread mode) |
| **T-IO** | Core loader thread (exactly 1 per process) | artifact open/mmap/verify/decompress, runtime `init` | The only thread allowed to do file I/O |
| **T-EXEC-n** | Core executor workers (default `min(4, big cores)`) | tensor ops inside a runtime call | May block for the whole inference duration |
| **T-MON** | Core monitor thread (1 per process, 1 Hz) | thermal/memory/battery sampling | Must never hold a lock while invoking a callback |
| **T-HOST** | Platform callback thread (`onTrimMemory`, thermal listeners, `BGTask` handler) | platform state | Foreign thread — identity **not** documented by the OS; treat as non-main even when it is main |

`T-EXEC-n` sizing is PROPOSED, not measured; it is a policy input in the device profile (`DESIGN.md` §3).

## 2. Hard platform constraints (what we are not free to choose)

1. **JSI is thread-affine.** `jsi.h`: a `Runtime` "cannot be used safely from multiple threads at once …
   This could mean using the Runtime from a single thread, using a mutex, doing all work on a serial queue";
   the rule covers "the methods of this class, and any method in the API which take a `Runtime&` as an
   argument", while destructors of runtime-associated objects "may occur on an arbitrary thread" (jsi.h,
   200). Cross-thread work therefore requires `CallInvoker::invokeAsync` / `invokeSync`
   (ReactCommon/CallInvoker.h, 200). **Consequence:** any core→JS notification is a hop onto T-JS, and any
   object whose destructor touches runtime state must be destroyed before the runtime.
2. **`invokeSync` is only valid from T-JS.** It runs the lambda inline on the JS thread; calling it from
   T-EXEC to make JS read a tensor would deadlock against the JS thread waiting on the executor. EdgeFlow
   forbids `invokeSync` outside T-JS.
3. **JNI is thread-local.** `JNIEnv*` is valid only on the thread that acquired it; local references are
   valid "for the duration of the current native method in the current thread" and persistence requires
   `NewGlobalRef`/`DeleteGlobalRef` (perf-jni, 200). Core threads that call Java must
   `AttachCurrentThreadAsDaemon`, and must detach before exit; the `JavaVM*` is cached in `JNI_OnLoad`.
4. **Java UI objects are `Looper`-bound.** A callback that touches a `View` must be posted to the main
   `Handler`. Core never posts directly; the binding does (it owns the `Handler`).
5. **Flutter: channels must be invoked on the platform's main thread**; the Dart side may call from the
   root isolate or a registered background isolate, and platform handlers may run on a background thread
   only with a Task Queue (platform-channels, 200). **FFI has no such rule** — a `dart:ffi` call simply runs
   on the calling isolate and blocks it. So: channel = main-thread rule + serialization; FFI = no
   serialization + caller-thread blocking.
6. **Android work must not hold the main thread.** ANR is raised when the main thread stops responding to
   input; the exact triggers are not restated here because the ANR doc was not fetched in this pass
   (open question Q1). The design budget in §3 is therefore a *design* budget, not an OS guarantee.
7. **iOS background time is granted, not requested.** `BGTaskScheduler` submits requests; the system decides
   when to run them (bgtaskscheduler doc, 200). Core must treat every background execution as revocable and
   must register an expiration handler.

## 3. Main-thread budget (PROPOSED, arithmetic shown)

At 60 Hz a frame is `1000/60 = 16.67 ms`; at 120 Hz, `1000/120 = 8.33 ms` (computed on host).
EdgeFlow's self-imposed limits:

| Call class | Max main-thread occupancy | Rationale |
|---|---|---|
| Metadata getters (`ef_model_info`, `ef_stats_snapshot`) | **≤ 100 µs**, no locks that T-IO can hold | a getter must never queue behind a model load |
| Admission decision (`ef_session_try_admit`) | **≤ 500 µs** — O(#sessions), default cap 32 sessions | pure arithmetic, no allocation above a preallocated slab |
| Anything touching bytes (`ef_session_run`, `ef_model_load`, `ef_model_compile`) | **0 µs** — must be async or off-thread | these take I/O and executor work |
| Callback delivery into the app | posted, never inline from core | JSI `invokeAsync`; Android `Handler.post`; iOS `DispatchQueue.main.async` |

## 4. The blocking contract (the acceptance table)

Legend: **B** = may block the calling thread for the stated class; **—** = must not be called from that
thread at all; **N** = non-blocking (bounded, allocation-free, lock-light).

| Operation | T-UI | T-JS | T-DART | T-CTRL | T-IO | T-EXEC | T-MON | Blocking class |
|---|---|---|---|---|---|---|---|---|
| `ef_engine_create` (no model) | N | N | N | N | — | — | — | ≤ 1 ms, no I/O |
| `ef_capabilities_query` | N | N | N | N | — | — | — | ≤ 5 ms (cached profile read) |
| `ef_model_probe` (read header, sizes) | — | — | — | — | B | — | — | IO-class, async by default |
| `ef_model_load` | — | — | — | — | B | — | — | IO-class + decompress; **async only** |
| `ef_model_compile` (device-specialize) | — | — | — | — | B | B | — | minutes; async only, cancellable |
| `ef_model_unload` (drop artifact refs) | B (≤ 1 ms) | B | B | — | — | — | — | may trigger `munmap`; never fsync |
| `ef_session_try_admit` | N | N | N | N | — | — | N | ≤ 500 µs, no allocation |
| `ef_session_open` | — | — | — | — | — | — | — | async; needs admitted budget |
| `ef_session_run` | — | — | — | — | — | B | — | full inference; async API, never sync from T-UI/T-JS |
| `ef_session_cancel` | N | N | N | N | — | — | N | ≤ 50 µs; sets a token, does not wait |
| `ef_session_close` | B (≤ 1 ms) | B (≤ 1 ms) | B (≤ 1 ms) | — | — | — | — | may wait for in-flight op **only** when `drain=true`, and only off T-UI |
| `ef_resource_pressure_report` (host→core) | N | N | N | N | — | — | N | must return in ≤ 2 ms; enqueues work, never evicts inline |
| `ef_stats_snapshot` | N | N | N | N | — | — | N | ≤ 100 µs, lock-free ring read |
| core→app event callback | — | — | — | — | — | — | — | delivered via hop (see §5) |

Rules that make the table enforceable:

- **R1.** Every `ef_*` entry point declares its blocking class in the header (`EF_BLOCK_NONE`,
  `EF_BLOCK_BOUNDED_US(n)`, `EF_BLOCK_IO`, `EF_BLOCK_COMPUTE`), and the binding generator refuses to emit a
  synchronous facade for anything other than `EF_BLOCK_NONE` / `EF_BLOCK_BOUNDED_US`.
- **R2.** Debug builds run a watchdog on T-UI/T-JS: exceeding the declared class by 10× aborts with the
  function name. This is how the contract is *tested*, not just documented.
- **R3.** The core never joins a thread while any caller thread waits on a lock the joined thread holds.
  Threads are joined only from `ef_engine_destroy` on a non-UI thread.

## 5. Callback delivery (the part everyone gets wrong)

| Core thread producing the event | Delivery |
|---|---|
| T-EXEC (progress/tensor-ready) | enqueue to the engine's event ring; T-CTRL drains; on RN, `CallInvoker::invokeAsync`; on Android, `Handler.post`; on iOS, `DispatchQueue.main.async`; on Dart, `NativeCallable.listener` (portable) |
| T-MON (thermal changed) | same ring, **coalesced to 1 Hz**, latest-wins |
| T-HOST (`onTrimMemory`) | converted immediately to `ef_resource_pressure_report`, which enqueues and returns |
| T-IO (load progress) | ring, coalesced per 5% |

No callback is ever invoked while a core mutex is held (deadlock with T-CTRL eviction otherwise), and no
callback may re-enter the core on the same thread with `drain=true` (documented; the debug build detects it).

## 6. Measurements we have not made (explicitly pending)

| Question | Status | Experiment |
|---|---|---|
| JSI sync host call cost vs. TurboModule promise hop | **NOT FOUND** — no published figure in RN docs | needs an RN host build; not possible on this host (no device/emulator) |
| `dart:ffi` call cost vs. `MethodChannel` for a 1 MB payload | **NOT FOUND** | needs Flutter toolchain — absent |
| JNI transition + local-ref churn per call | **NOT FOUND** | needs Android SDK — absent |
| Whether `onTrimMemory` is delivered on the main thread | **POSSIBLE** (commonly reported; docs do not state the thread) | requires instrumentation on device |

Until measured, EdgeFlow's rule is conservative: **assume every boundary crossing is expensive and keep
tensors out of it** (zero-copy handles, not copied buffers).

## 7. Lock hierarchy (deadlock prevention)

`registry → artifact_store → session_table → engine_state`. Locks are always taken in that order, never
upward, and never held across a callback, an I/O call, or a runtime `run()`. T-MON takes only
`engine_state` (try-lock) so it can never stall admission.
