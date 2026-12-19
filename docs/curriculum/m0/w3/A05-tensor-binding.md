# W3 A05 — Tensor Conversion and Input Binding

**State:** `done`

Turn one validated EdgeFlow `Buffer` into the ExecuTorch tensor value the loaded Method expects,
without letting an ExecuTorch type out of the adapter.

## What happens in `execute()`

1. `input.size() == input_spec.byte_count` — otherwise `EF_INVALID_ARGUMENT` **before** any ET call
2. Build a local `TensorImpl(input_scalar_type, rank, input_sizes, data, input_dim_order, input_strides,
   TensorShapeDynamism::STATIC)` over the caller's bytes (the ET API takes non-const pointers; the
   Method only reads them)
3. Wrap it: `Tensor` → `EValue`
4. `method.set_input(input_value, 0)` → non-`Ok` → `map_et_error` → `StatusError`

The `TensorImpl`/`EValue` are stack locals rebuilt on every call, so a previous call's wrapper is never
read. The sizes / dim-order / stride arrays live in the adapter (`Impl`) for the whole lifetime.

## Ownership

- Input bytes are **borrowed for the duration of the call** (ADR-0001). Memory-planned inputs are copied
  by `set_input`; for other inputs the pointer stays valid until `execute()` returns.
- The adapter holds no pointer to the caller's buffer after `execute()` returns.

## Acceptance criteria

- [x] Size mismatch rejected with `EF_INVALID_ARGUMENT` and the Method is never invoked
- [x] `TensorImpl` built from metadata-copied sizes / dim order / strides
- [x] `set_input` failure mapped through `map_et_error`
- [x] Caller can drop its input buffer as soon as `execute()` returns (output already copied)
- [x] Rebinding two different inputs produces two different outputs; the same input reproduces the same output

## Evidence

`EdgeFlowExecuTorchAdapterTest`: wrong-size input → `StatusError(EF_INVALID_ARGUMENT)`, rebind check
(`A`, `-A`, `A` again), parity of the first run vs `models/expected.f32`.

## Limit

One input tensor at index 0 (M0 scope); multi-input models are rejected at load time.

**Next:** A06 — Method Execution and Error Mapping
