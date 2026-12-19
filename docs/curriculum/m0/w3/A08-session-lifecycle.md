# W3 A08 — Session Lifecycle and Resource Cleanup

**State:** `done`

Make adapter construction all-or-nothing and destruction deterministic: no leak, no use-after-free, no
half-initialized session.

## Construction

`ExecuTorchAdapter` owns a private `Impl` whose members are declared in construction order:

```
strings → loader result → program result → method arena → planned buffers → planned spans
→ planned memory view → temp arena → method allocator → planned allocator → temp allocator
→ MemoryManager → Method result → specs + binding arrays
```

A failure at any stage throws `StatusError`; `impl_` has never been published, so the partially built
`Impl` is destroyed in reverse order and the constructor exits with an exception. No handle is
registered, no predictor exists.

## Destruction

C++ destroys members in reverse declaration order, which is exactly ExecuTorch's required order
(ADR-0005): `Method → MemoryManager → allocators → arena bytes → Program → loader`. `warm`ed state and
specs are plain values.

## Acceptance criteria

- [x] Failed load (empty / truncated / garbage / missing / unknown method) leaves no usable adapter
- [x] 100 construct → execute → destroy cycles clean (Debug and ASan/UBSan lanes)
- [x] Output buffers already handed out survive adapter destruction
- [x] `warm()` idempotent; a failed warm does not mark the adapter warm
- [x] No manual `new`/`delete` outside RAII containers (`unique_ptr` arrays, `optional` objects)

## Evidence

`EdgeFlowExecuTorchAdapterTest` — 100 cycles with parity checked at cycle 0 and 99; "output survives
adapter destruction" checked against `expected.f32`; corrupt/missing/truncated loads then a successful
load. Sanitizer lane `ctest -R EdgeFlow` 24/24.

## Limit

No explicit public `close` verb: `ExecutionInterface` has none (D1); lifecycle is the predictor/engine
handle release already fixed in W2 A06/A09.

**Next:** A09 — End-to-End Parity and Adapter Conformance
