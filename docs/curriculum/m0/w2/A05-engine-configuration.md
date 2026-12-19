# A05 — Engine Configuration

**State:** `done`

Configuration is a versioned struct, not a growing argument list. Validation happens once, at the
boundary, and produces a status the caller can branch on.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Public struct | ``core/include/edgeflow/ef_types.h`` | `struct_size`, `struct_version`, `max_sessions`, `storage_root`, `flags` |
| Internal value object | ``core/src/engine/engine_config.h`` | `EngineConfig` with owned `std::string storage_root` |
| Parser | ``core/src/engine/engine_config.cpp`` | checks size ≥ `sizeof`, version == 1, `max_sessions > 0`, non-null and non-empty `storage_root`, `flags == 0` |
| Transactional failure | ``c_api.cpp`` | `*out_engine` is nulled before validation, so a failed create never leaves a stale pointer |

## Acceptance criteria

- Every rejection uses the most specific status: `EF_INVALID_ARGUMENT` for malformed input, `EF_NOT_SUPPORTED` for a version or flag this build cannot honour
- A smaller `struct_size` (an older caller) is rejected explicitly, not read out of bounds
- A future version number is rejected with `EF_NOT_SUPPORTED`, not silently accepted

## Verification

Evidence today: `EdgeFlowEngineConfigTest`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/api-design.md` §2.1
- `docs/reference/architecture/lifecycle-model.md`

**Next:** A06 — Engine Lifecycle
