# A02 — Public Headers

**State:** `done`

The headers are the product. They must compile as C11, as C++17, in a consumer's project, with no
transitive dependency on the implementation.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Umbrella header | ``core/include/edgeflow/edgeflow.h`` | includes export, types, core, status — nothing else |
| Core surface | ``core/include/edgeflow/ef_core.h`` | `ef_version`, `ef_engine_create`, `ef_engine_destroy` inside one `extern "C"` block |
| Compatibility header | ``core/include/edgeflow/ef_engine.h`` | deprecated alias that forwards to `ef_core.h`, kept so early consumers do not break |
| Types | ``core/include/edgeflow/ef_types.h`` | config, dtype enum, tensor descriptor, rank limit |
| Status | ``core/include/edgeflow/ef_status.h`` | status enum plus `ef_status_string` and `ef_last_error_message` |
| Include guards | `all public headers` | `#ifndef EDGEFLOW_<NAME>_H` — no `#pragma once` in public headers, for maximum compiler portability |

## Acceptance criteria

- Header set compiles under `-std=c11 -Wall -Wextra -Wpedantic` as a standalone translation unit
- Header set compiles under `-std=c++17` with no warning
- No public header includes a C++ standard header or a private `core/src` path

## Verification

Evidence today: `EdgeFlowPublicHeaderTest` (compiled with `C_STANDARD 11`).

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/api-design.md` §2
- `docs/reference/architecture/package-architecture.md`

**Next:** A03 — Status and Error Handling
