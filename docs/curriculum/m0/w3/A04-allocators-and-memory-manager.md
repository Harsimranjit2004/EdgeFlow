# W3 A04 — Allocator and MemoryManager Integration

**State:** `done`

Provide the memory ExecuTorch Method initialization and execution need, with owned capacity and a
destruction order that cannot leave the Method dangling.

## What was built

| Resource | Source |
|---|---|
| Planned buffers | one per `method_meta.num_memory_planned_buffers()`, sized by `memory_planned_buffer_size(i)` (negative → `EF_RUNTIME_ERROR`; zero-sized logical region gets a 1-byte allocation with a 0-length span) |
| Method arena | `method_arena_bytes`, default **4 MiB** (constructor parameter) |
| Temporary arena | `temp_arena_bytes`, default **1 MiB** (constructor parameter) |
| Allocators | `MemoryAllocator(method_arena)`, `HierarchicalAllocator(planned spans)`, `MemoryAllocator(temp_arena)` |
| Manager | `MemoryManager(&method_allocator, &planned_allocator, &temp_allocator)` |
| Method | `program.load_method(method_name, &memory_manager)`; checks `inputs_size() == 1`, `outputs_size() == 1` |

Arena sizes outside `1..UINT32_MAX` are rejected with `EF_INVALID_ARGUMENT`.

## Destruction order (member order guarantees it)

```
Method → MemoryManager → temp allocator → planned allocator → method allocator
       → temp arena → planned spans → planned buffers → method arena → Program → loader
```

Allocation failure surfaces as `bad_alloc` → `EF_OUT_OF_MEMORY` through `boundary`; there is no silent
heap fallback.

## Acceptance criteria

- [x] Planned buffer sizes come from the model metadata, not constants
- [x] Method + temp arenas configured per adapter instance
- [x] Method loads through the real `MemoryManager`
- [x] Reverse destruction order documented in ADR-0005 and implemented by member order
- [x] Repeated construct/execute/destroy is clean under the ASan/UBSan lane

## Evidence

`EdgeFlowExecuTorchAdapterTest`: 100 construct/execute/destroy cycles at atol 1e-5 / rtol 1e-4 (first and
last cycle compared); sanitize lane `ctest -R EdgeFlow` 24/24.

## Limit

No global memory governor or pooling (M4/M5). The arena sizes are configuration, not measured peaks.

**Next:** A05 — Tensor Conversion and Input Binding
