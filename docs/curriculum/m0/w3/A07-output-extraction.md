# W3 A07 — Output Extraction and Buffer Copy

**State:** `done`

Validate the ExecuTorch output tensor and copy its bytes into an EdgeFlow-owned `Buffer` so the result
is independent of the Method arena.

## What happens

1. `method.get_outputs(outputs.data(), 1)` → non-`Ok` → `map_et_error`
2. `outputs[0].isTensor()` → else `EF_RUNTIME_ERROR("Model output is not a tensor")`
3. Contract checks on the tensor:
   - `scalar_type() == output_scalar_type`
   - `dim() == output_spec.rank`
   - `nbytes() == output_spec.byte_count`
   - each `size(d)` equals `output_spec.shape[d]`
4. `const_data_ptr()` non-null → else `EF_RUNTIME_ERROR("Model output storage is null")`
5. `Buffer::copy_from(output_data, output_spec.byte_count)` → returned `shared_ptr<Buffer>`

## Ownership

- ET output memory belongs to the Method/allocator; it is treated as borrowed and copied **before**
  `execute()` returns.
- The returned `Buffer` is owned by EdgeFlow (ADR-0001), immutable to the caller, released exactly once
  by `ef_buf_release`, and survives adapter destruction.

## Acceptance criteria

- [x] Output shape / dtype / byte count checked against the metadata-derived spec
- [x] Bytes copied into a new `Buffer`; no ET pointer escapes
- [x] Output from a first call is unchanged after later executions
- [x] Output remains readable after the adapter that produced it is destroyed
- [x] Output survives `ef_predictor_destroy` / `ef_buf_release` rules from W2 A08

## Evidence

`EdgeFlowExecuTorchAdapterTest`: `first_snapshot` compared byte-for-byte after a second and a third
execution; output compared to `models/expected.f32` (10 floats, atol 1e-5 / rtol 1e-4) after the adapter
left scope. `EdgeFlowPredictorExecutorchAbiTest`: `ef_buf_data` size 40, parity, repeated predict identical.

## Limit

One output tensor at index 0 (M0 scope).

**Next:** A08 — Session Lifecycle and Resource Cleanup
