# A06 — Engine Lifecycle

**State:** `done`

The engine is the root of the object graph: create it, use it, destroy it. This is the first complete
vertical of the ABI, and the template every later handle follows.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Creation | ``core/src/api/c_api.cpp`` | validate → construct `Engine` → register → return token |
| Destruction | ``c_api.cpp`, `handle_registry.cpp`` | null-safe, idempotent-safe (second destroy reports `EF_INVALID_HANDLE`), releases outside locks |
| Engine object | ``core/src/engine/engine.h`` | `HandleObject` subclass holding an immutable `EngineConfig` |
| C conformance | ``tests/conformance/test_engine_lifecycle.c`` | config validation, null out-pointer, transactional failure, 1,000 cycles, unknown handle |
| Demo consumer | ``examples/native/edgeflow_demo.c`` | the smallest real C program that uses the ABI |

## Acceptance criteria

- `ef_engine_create(&config, NULL)` returns `EF_INVALID_ARGUMENT` and does not crash
- `ef_engine_destroy(NULL)` is a no-op that clears the error message
- Destroying a foreign pointer such as `(ef_engine_t*)0x12345` returns `EF_INVALID_HANDLE`, never dereferences
- 1,000 sequential create/destroy cycles in one process leave no live handle behind

## Verification

Evidence today: `EdgeFlowEngineLifecycleTest`, `EdgeFlowCoreTest`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/lifecycle-model.md`
- `docs/reference/architecture/memory-ownership.md`

**Next:** A07 — Tensor Descriptors
