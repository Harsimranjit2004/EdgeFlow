# W3 A01 — Adapter Boundary and Contract

**State:** `done`

Freeze the seam before linking a runtime: what the adapter receives, what it owns, what statuses it
can report, and how a model path reaches it.

## What was decided (ADR-0005, D1–D9)

| # | Decision |
|---|---|
| D1 | `ExecutionInterface` unchanged: `input_spec()`, `output_spec()`, `warm()`, `execute(const Buffer&)` |
| D2 | Adapter lives in `core/src/adapter/executorch/`; pimpl keeps every ET type out of every EdgeFlow header |
| D3 | Separate static lib `edgeflow_executorch_adapter`, ET linked `PRIVATE`; `libedgeflow` stays runtime-free |
| D4 | M0 model name = `.pte` path; built-in resolver maps an existing `.pte` to an adapter (`Engine::set_executor_resolver`); explicit `register_executor` wins |
| D5 | Specs derived from `method_meta`: 1 input + 1 output, `Tag::Tensor`, rank 1..8, positive dims, contiguous `dim_order`, supported dtype, `nbytes` match |
| D6 | `warm()` = one throwaway execute over a zero-filled input; idempotent |
| D7 | Planned buffers sized from metadata; 4 MiB method arena + 1 MiB temp arena defaults, constructor parameters; no heap fallback |
| D8 | ET errors mapped by `map_et_error`; thrown as `error::StatusError`; caught by `boundary` before `std::exception` |
| D9 | Adapter not thread-safe; `Predictor` serialises calls; fresh `TensorImpl`/`EValue` per run |

## Acceptance criteria

- [x] Contract table (validate / load / run / close, tensors, errors) written in ADR-0005
- [x] Error mapping table ET `Error` → `ef_status_t`
- [x] Ownership + reverse destruction order documented
- [x] Proposed internal names/signatures recorded; none in a public header
- [x] Fake-adapter contract test passes without ExecuTorch include dirs
- [x] Public headers unchanged; 21 `ef_*` exports unchanged

## Evidence

`docs/decisions/ADR-0005-executorch-adapter.md`; `tests/unit/test_adapter_contract.cpp`
(`EdgeFlowAdapterContractTest`): seam implementable with EdgeFlow types only, factory lookup,
missing-name → null, throwing factory → `EF_INVALID_ARGUMENT` through `boundary`, null/short output →
`EF_RUNTIME_ERROR` with nothing published, wrong-size input rejected before execution, unsupported
dtype rejected by `validate_tensor_desc`, release-once handle policy, output surviving predictor
destruction, `StatusError` status + message preserved.

## Limit

The seam is synchronous and single-tenant: no queue, no cancellation, no pooling — those are M4/M5.

**Next:** A02 — ExecuTorch Build and Link Integration
