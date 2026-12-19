# W3 A03 — Model Validation, Program and Method Loading

**State:** `done`

Load the model through ExecuTorch and validate its contract before allocating anything. No TinyCNN
shape, dtype or method name is hard-coded in the adapter.

## Load sequence

1. Reject empty model path / empty method name (`EF_INVALID_ARGUMENT`)
2. `FileDataLoader::from(path, alignof(std::max_align_t))` → missing/unreadable → `EF_NOT_FOUND`
3. `Program::load(&loader, Program::Verification::InternalConsistency)` → failure mapped by `map_et_error`
4. `program.method_meta(method)` → unknown method → `EF_INVALID_ARGUMENT` (ET reports `InvalidArgument`)
5. Metadata checks: exactly 1 input + 1 output, both `Tag::Tensor`, both tensor metas readable
6. `build_tensor_spec(TensorInfo)`:
   - scalar type → `ef_dtype_t` (Float/Half/Char/Byte/Int/Long/Bool, else `EF_NOT_SUPPORTED`)
   - rank 1..8, every dim > 0, `dim_order` identity (row-major contiguous)
   - element-count and byte-count overflow guards
   - `nbytes() == element_count * dtype_size`
7. Store `loader_result` then `program_result` (loader outlives Program), copy specs and binding
   scratch (`input_sizes`, `input_dim_order`, computed `input_strides`)

## Error type

`core/src/error/status_error.h` — `error::StatusError(ef_status_t, message)`; `error::boundary`
catches it before `std::exception`, so a specific status survives to the C ABI and the message lands in
the thread-local last-error slot.

## Acceptance criteria

- [x] Valid fixture yields metadata-derived specs: input F32 rank 4 `[1,3,32,32]` (3072 el / 12288 B),
      output F32 rank 2 `[1,10]` (10 el / 40 B)
- [x] Missing file → `StatusError(EF_NOT_FOUND)` naming the path
- [x] Unknown method → `StatusError(EF_INVALID_ARGUMENT)`
- [x] Empty / truncated (64 B) / garbage (256 B) model → non-OK `StatusError` with message
- [x] A failed construction publishes nothing; a later valid load succeeds

## Evidence

`EdgeFlowExecuTorchAdapterTest` (A03 case set) + `EdgeFlowAdapterContractTest` boundary checks.

## Limit

One method, one input, one output per method (M0 scope). Multi-input models are `EF_NOT_SUPPORTED`.

**Next:** A04 — Allocator and MemoryManager Integration
