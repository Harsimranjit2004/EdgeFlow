# A01 — ABI Fundamentals

**State:** `done`

Every EdgeFlow entry point is a C function with a stable calling convention, opaque handles, and
no C++ type in its signature. Getting this wrong cannot be fixed later without a soname break.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Opaque handle typedefs | ``core/include/edgeflow/ef_types.h`` | `ef_engine_t`, `ef_predictor_t`, `ef_run_t`, `ef_buf_t` are `struct` forward declarations with no public definition |
| Export macro | ``core/include/edgeflow/ef_export.h`` | `EF_API` = dllexport/dllimport on Windows, default visibility on ELF/Mach-O |
| Hidden visibility | ``core/CMakeLists.txt`` | `CXX_VISIBILITY_PRESET hidden` — only `EF_API` symbols escape the shared object |
| C linkage | ``core/src/api/c_api.cpp`` | every definition is `extern "C" EF_API` |
| Struct negotiation | ``ef_types.h`, `ef_status.h`` | `struct_size` + `struct_version` are the first two fields of every public struct |

## Acceptance criteria

- `nm -gU build/core/libedgeflow.dylib` shows only `_ef_*` symbols (no `_ZN6edgeflow…` beyond RTTI needs)
- A C11 translation unit includes `<edgeflow/edgeflow.h>` and links without a C++ runtime wrapper
- Adding a field to `ef_engine_config_t` does not change any function signature

## Verification

Evidence today: `EdgeFlowPublicHeaderTest`, `EdgeFlowCoreTest`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/api-design.md` §2
- `docs/reference/architecture/lifecycle-model.md`

**Next:** A02 — Public Headers
