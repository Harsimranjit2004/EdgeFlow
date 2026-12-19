# A07 — Tensor Descriptors

**State:** `done`

A tensor crossing the ABI is a descriptor: dtype, rank, shape, pointer, size. Validation must be able
to trust its arithmetic on hostile input, and must never read the data it describes.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Descriptor | ``core/include/edgeflow/ef_types.h`` | `ef_tensor_desc_t` with `EF_MAX_TENSOR_RANK` = 8, row-major, `flags` reserved-zero |
| Internal spec | ``core/src/tensor/tensor_spec.h`` | `TensorSpec` with shape, derived strides, element count, byte count — copies metadata, keeps no pointers |
| Validation | ``core/src/tensor/tensor_validation.cpp`` | rejects null, undersized struct, wrong version, rank 0 or > 8, unknown dtype, non-zero flags, null data, non-positive dims, `size_t` overflow in element and byte count, and `data_size < byte_count` |
| Dtype table | ``core/src/tensor/dtype.h`, `dtype.cpp`` | size, known-ness, and runtime-support are three different questions |
| Layout conformance | ``tests/conformance/test_tensor_layout.c`` | `_Static_assert` on every field offset |

## Acceptance criteria

- Validation never dereferences `descriptor->data` (a descriptor with `data = (void*)1` and correct sizes is valid)
- `INT64_MAX` dimensions are rejected without signed overflow
- On failure the output `TensorSpec` is left unchanged
- A C consumer can compute the same byte count from the header alone

## Verification

Evidence today: `EdgeFlowTensorValidationTest`, `EdgeFlowTensorSpecTest`, `EdgeFlowDtypeTest`, `EdgeFlowTensorLayoutTest`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/data-plane.md`
- `docs/reference/architecture/api-design.md` §2.3

**Next:** A08 — Buffer Ownership
