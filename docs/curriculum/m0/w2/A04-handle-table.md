# A04 — HandleTable

**State:** `done`

Handles are the only way a caller names an object. A handle table gives typed lookup, safe erase,
and a public token that is never dereferenced — so a wrong, stale or foreign handle is a status code.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Typed storage | ``core/src/engine/handle_table.h`` | `unordered_map<HandleId, Entry{HandleType, shared_ptr<HandleObject>}>` under one mutex |
| Insert | ``core/src/engine/handle_table.cpp`` | rejects null objects, rejects `kInvalidHandle`, detects id-space exhaustion, bumps `next_id_` with saturation |
| Lookup | ``handle_table.cpp`` | returns null on invalid id, missing id, or type mismatch — type confusion cannot return an object |
| Erase | ``handle_table.cpp`` | moves the shared_ptr out under the lock, resets it after unlock so destructors never run under the table mutex |
| Public token mapping | ``core/src/api/handle_registry.cpp`` | `ef_engine` / `ef_buf` are one-byte allocated tokens, kept in `retired_tokens_` so an address is never reused |
| Test observability | ``core/src/api/handle_registry.h`` | active/retired counts and retained bytes, exposed for unit tests only |

## Acceptance criteria

- A destroyed handle is never revived: the token outlives the object, so its address cannot alias a new engine
- Destroying an already-destroyed handle returns `EF_INVALID_HANDLE` and leaves the live engine untouched
- A `ef_buf_t*` passed where `ef_engine_t*` is expected fails the type check
- Concurrent create/destroy from multiple threads does not corrupt the registry (TSan-clean)

## Verification

Evidence today: `EdgeFlowHandleTableTest`, `EdgeFlowHandleRegistryUnitTest`, `EdgeFlowEngineLifecycleTest`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/component-architecture.md` §4 (handles)
- `docs/reference/architecture/threading-model.md`

**Next:** A05 — Engine Configuration
