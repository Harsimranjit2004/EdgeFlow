# A09 — Predictor Interface

**State:** `done`

A predictor is one configured inference endpoint: an engine reference, an execution implementation, and
the input/output contract it promises. It is the first ABI verb that carries data, and the first object a
normal application holds.

## Deliverables (as shipped)

| Piece | Path | What it does |
|---|---|---|
| Public header | `core/include/edgeflow/ef_predictor.h` | `ef_predictor_create` / `warm` / `input_spec` / `output_spec` / `predict` / `destroy` |
| Predictor object | `core/src/predictor/predictor.{h,cpp}` | Retains `shared_ptr<Engine>` + `ExecutionInterface`, captures both `TensorSpec`s, serializes calls |
| Executor selection | `core/src/engine/engine.{h,cpp}` | Private name → `ExecutorFactory` map; never crosses the ABI |
| C ABI layer | `core/src/api/c_api_predictor.cpp` | Six entry points, all through `error::boundary`, handles resolved before use |
| Registry | `core/src/api/handle_registry.{h,cpp}` | `register_predictor` / `acquire_predictor` / `release_predictor` + token discipline |
| Contract comparison | `core/src/tensor/tensor_spec.h` | `tensor_specs_match` — dtype, rank, active dims, byte count |
| Tests | `tests/unit/test_predictor.cpp`, `tests/conformance/test_predictor_abi.c`, `tests/fixtures/mock_executor.h`, `tests/fixtures/predictor_test_support.cpp` | internal contract + pure-C conformance |

## Decisions

Recorded in `docs/decisions/ADR-0002-predictor-contract.md`: the model is selected by a name the engine
resolves to a private factory; the predictor holds a shared engine reference and outlives the public
engine handle; output is an `ef_buf_t` per ADR-0001; warm is public, idempotent and never predicts;
concurrent calls are serialized internally; expected failures are statuses, executor exceptions are
translated by the boundary.

**Divergence from the original sketch on this page.** It listed an `ef_predictor_spec_t`,
`ef_predictor_schema` and provider bindings. Those belong to the Predictor Management component (C6/M8),
not to W2: A09 shipped the narrow surface the upstream assignment asks for, and no public struct was
frozen that M8 would have to keep.

## Acceptance criteria

- [x] `ef_predictor_create` with a null engine, null out-pointer, null/empty name or unknown model
      returns the documented status and leaves `*out_predictor` null
- [x] `ef_predictor_warm` is idempotent: two calls warm one instance (`warm_calls() == 1`)
- [x] Warm on an unregistered model never happens — resolution fails at create with `EF_NOT_FOUND`
- [x] `ef_predictor_input_spec` / `ef_predictor_output_spec` expose the contract with `data == NULL` and
      `data_size` as the required byte count
- [x] Predictor handles are type-checked: an engine handle is rejected, never dereferenced
- [x] `predict` copies borrowed input, never retains it, and publishes nothing on failure
- [x] No `ef_run_t`, no queue, no background thread anywhere in the diff

## Verification

```bash
cmake --build build && ctest --test-dir build -R EdgeFlow --output-on-failure
```

Closed on 2026-12-13: **16/16** in Debug, Release, ASan+UBSan and TSan lanes. `nm -gU` on the shared
library shows exactly the six `_ef_predictor_*` symbols and no other new export.

## References

- `docs/decisions/ADR-0002-predictor-contract.md`
- `docs/reference/architecture/api-design.md` §2.2
- `docs/reference/modules/05-predictor-management/DESIGN.md` (broader C6 design — not implemented here)

**Next:** A10 — Run and Execution Interface
