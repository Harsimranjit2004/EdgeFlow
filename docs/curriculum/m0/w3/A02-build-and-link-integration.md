# W3 A02 — ExecuTorch Build and Link Integration

**State:** `done`

Make the real ExecuTorch libraries and headers available to the adapter target without leaking them
into `libedgeflow` or into public headers.

## Build shape

| Piece | Setting |
|---|---|
| Option | `EDGEFLOW_ENABLE_EXECUTORCH_ADAPTER` (default `ON`) |
| Target | `edgeflow_executorch_adapter` (STATIC, alias `edgeflow::executorch_adapter`) |
| Include dirs | `core/src`, `core/include` PRIVATE; ET headers arrive via linked imported targets |
| Link | `PUBLIC edgeflow::edgeflow`; `PRIVATE EdgeFlowExecuTorchRuntime / DataLoader / Core / PortableKernels` |
| Operators | `EXECUTORCH_PORTABLE_OPS_LIBRARY` force-loaded (`-force_load` on Apple, `--whole-archive` otherwise) as an `INTERFACE` link option |
| Runtime init | `::executorch::runtime::runtime_init()` via `std::call_once` before the first load |

## Acceptance criteria

- [x] Adapter target compiles against the real ET headers and links the ET archives
- [x] ET include dirs and archives are private to the adapter target
- [x] `libedgeflow.dylib` has no ET symbols and no ET dylib dependency
- [x] A C client still compiles with only `-Icore/include`
- [x] Existing 26 tests + 2 new ET tests pass; public headers unchanged

## Evidence

- `cmake --build build --target edgeflow_executorch_adapter` → `Linking CXX static library libedgeflow_executorch_adapter.a`
- Adapter archive references real ET symbols (`nm -u`: ET runtime/data-loader/executor symbols)
- `nm -gU build/core/libedgeflow.dylib | grep -c ' _ef_'` → **21**; `grep -ci executorch` → **0**
- `otool -L build/core/libedgeflow.dylib | grep -ci executorch` → **0**
- C client compiled with `-Icore/include` only
- Namespace note: inside `namespace edgeflow::adapter::executorch`, ET names must be qualified `::executorch::…`

## Limit

The ExecuTorch archives are the prebuilt **Debug** build in every EdgeFlow lane; they are not
instrumented by ASan/UBSan/TSan.

**Next:** A03 — Model Validation, Program and Method Loading
