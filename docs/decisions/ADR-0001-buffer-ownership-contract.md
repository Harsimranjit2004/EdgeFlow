# ADR-0001 — Buffer ownership contract for the public C ABI

**Status:** Accepted
**Date:** 2026-12-13
**Assignments:** W2 A08 (Buffer Ownership), consumed by A09 and A10
**Supersedes:** none

## Context

`core/src/buffer/` already owned its bytes correctly behind C++ types (`Buffer`, `OutputOwner`), but
`ef_buf_t` was only a forward declaration: the opaque handle existed in the header and in the handle
registry, and was unreachable from C. Any assignment that hands bytes to a caller — A09's predictor, and
especially A10's run result — would have had to invent its own ownership rules, which is how a second
release path gets created and never removed.

The upstream A08 specification requires the contract to be decided explicitly before signatures exist
(§10, §16) and forbids marking the public buffer ABI complete because the internal class compiles (§13).

## Decisions

| # | Question | Decision | Why |
|---|---|---|---|
| 1 | Public identity | Standalone opaque `ef_buf_t`; no C++ type in any public header | A binding written in C, Kotlin/JNI or Swift must be able to hold and release it |
| 2 | Who creates output bytes | EdgeFlow, by copying into `Buffer` storage | The runtime's memory cannot be retained safely across every adapter; a copy is the only contract that holds for all of them |
| 3 | Ownership model | Exactly one public owner; **no public retain** | A retain/release pair doubles the ways to get it wrong and nothing in M0 needs it |
| 4 | Mutability | Immutable to the caller; `BufferAccess::mutable_data` stays private | The caller never needs to write an output, and a mutable view invites races with a reader |
| 5 | Outlive `ef_run_t`? | Yes | The buffer owns a heap allocation; nothing about a run's lifetime governs it |
| 6 | Outlive `ef_engine_t`? | Yes | Storage never belonged to the engine; releasing after `ef_engine_destroy` is legal and is tested |
| 7 | Null release | No-op that clears the last error | Matches `ef_engine_destroy(NULL)`; shutdown paths do not need to special-case absence |
| 8 | Stale / foreign / wrong-type handle | `EF_INVALID_HANDLE`, handle never dereferenced | The registry is the only authority; the token is a map key |
| 9 | Failed creation | `*out_buf` is set to NULL before validation; no handle is published | A failure must not leave a half-built handle in the caller's variable |
| 10 | Partial multi-output failure | Publish nothing; release every buffer already built | A10 must not be able to expose a partially filled result set |
| 11 | Allocator boundary | Only `Buffer`/`ef_buf_release` frees EdgeFlow storage; EdgeFlow never frees caller memory | Allocator mismatch across runtimes and languages is the failure class this ADR exists to prevent |
| 12 | Debug double-release detector | Not added | The registry already rejects a stale token deterministically; a second mechanism would test the same invariant twice |

## Consequences

- `ef_buf_create` copies, so an output costs one copy at the boundary. That is the documented default
  across all language facades; a future zero-copy path must be adapter-specific and opt-in, and must not
  change this contract.
- A caller that forgets `ef_buf_release` leaks, by design: there is no GC and no engine-owned reaper.
  Leak tooling, not lifetime magic, is the answer.
- Because a buffer may outlive the engine, engine teardown has no obligation to walk live buffers. The
  handle registry keeps tokens alive until process exit, which is what makes a stale release detectable
  rather than undefined.
- A09 must take its input by borrow (tensor descriptor `data`) and hand back outputs as `ef_buf_t`. It
  must not add a second ownership type.

## Where each decision is enforced

| Decision | Code | Test |
|---|---|---|
| Copy, not alias | `Buffer::copy_from` → `memcpy` | `EdgeFlowBufferAbiTest` case 8 (source mutated after create) |
| One public owner, no retain | `ef_buf.h` has no retain function | header review; `nm` shows only create/data/release |
| Immutable view | `ef_buf_data` returns `const void*` | conformance test only ever reads |
| Outlives engine | registry stores buffers independently of `Engine` | `EdgeFlowBufferAbiTest` cases 20–21 |
| Null release no-op | `ef_buf_release` returns `EF_OK` before lookup | `EdgeFlowBufferAbiTest` case 18 |
| Stale/wrong-type handle | `acquire_buffer` / `release_buffer` map lookup | cases 11, 15, 17, 19 |
| Transactional failure | `*out_buf = nullptr` before validation | cases 1–3, 22 |
| No exception across ABI | `edgeflow::error::boundary` on all three entry points | `EF_OUT_OF_MEMORY` case 22 |
| Exact hook signature | `static_assert` in `output_owner.cpp` | compile-time |

## Validation record

Toolchain: Apple clang 21.0.0 (arm64-apple-darwin25.6.0), CMake 4.3.2, macOS 26.6.2, Ninja.

```bash
ctest --test-dir build          -R EdgeFlow   # Debug
ctest --test-dir build-release  -R EdgeFlow   # Release
ctest --test-dir build-sanitize -R EdgeFlow   # ASan + UBSan
ctest --test-dir build-tsan     -R EdgeFlow   # TSan
```

Result: **14/14 passing in all four lanes** (13 pre-existing tests plus `EdgeFlowBufferAbiTest`).

Sanitizer scope, stated honestly: the EdgeFlow library and tests are instrumented; the prebuilt
ExecuTorch static archives linked into `edgeflow_low_level` are not. TSan exercises the new
concurrent allocate/release and concurrent-read cases in `EdgeFlowBufferUnitTest`; it does not and cannot
cover a release racing a read, because that is explicitly not a supported pattern (see Decision 5 and the
thread-safety note in `buffer.h`).

Exported surface after the change (`nm -gU build/core/libedgeflow.dylib`):

```
_ef_buf_create
_ef_buf_data
_ef_buf_release
```

…and no non-`_ef_` exported symbols, so the visibility preset still holds.

## Alternatives rejected

1. **Return the runtime's buffer with a deleter (zero-copy).** Rejected for M0: it is adapter-specific,
   makes output lifetime depend on the runtime's scratch memory, and cannot be expressed once for
   ExecuTorch, Core ML and LiteRT.
2. **Public retain/release pair.** Rejected as unspecified and unneeded; a single owner plus the registry's
   stale detection covers the same ground with fewer states.
3. **Buffer owns itself and frees on engine destroy.** Rejected: it makes shutdown order a correctness
   requirement for the caller and creates use-after-free for a result read after teardown.
4. **Return raw `const void*` plus a length, no handle.** Rejected: no release path, and the pointer would
   outlive nothing.

## Follow-ups

- A10 must define result assembly against Decision 10 and must not introduce a competing release path.
- If a future adapter can prove a stable retained output with a matched deleter, that becomes a second,
  opt-in creation path — this contract stays the default.
