# W0 A02 — Tensor Wire Format

**State:** `done`

Before any ABI exists, two peers must agree on what the bytes mean. This assignment fixes that agreement
once, in a file that can be checked.

## The contract

| Property | Value | Consequence |
|---|---|---|
| Input shape | `[1, 3, 32, 32]` | 3,072 Float32 elements = 12,288 bytes |
| Output shape | `[1, 10]` | 10 Float32 elements = 40 bytes |
| dtype | `float32` | 4 bytes per element, no packing |
| Byte order | little-endian | the `.f32` fixtures are raw native-order dumps |
| Layout | row-major contiguous | strides are derived, never transmitted |

## Acceptance criteria

- [x] The contract is machine-readable, not prose (`models/fixture.json`)
- [x] Element count and byte count are computed from the shape, not hard-coded twice
- [x] The public dtype enum in `ef_types.h` covers exactly these wire types
- [x] A mismatch is rejected, never coerced

## Evidence

`models/fixture.json` records `input_shape`, `output_shape`, `dtype: float32`, `byte_order: little`,
`method: forward`, `torch_version: 2.16.0` and the model `sha256`
(`b1b35f7744705562f63964390c928152340fdc41e7d79bbe558fafaf209168c3`).
`models/input.f32` is 12,288 bytes; `models/expected.f32` is 40 bytes — the shapes above, on disk.

## Limit

Little-endian is an assumption this checkout makes, documented in the README, not a portability guarantee.

**Next:** A03 — Memory Planning and Arenas
