# W1 A02 — Fixtures and Reproducibility

**State:** `done`

A test that regenerates its own expected values proves nothing. Fixtures are pinned by hash, and the
manifest says what produced them.

## What is recorded

| Field | Purpose |
|---|---|
| `sha256` | the exact model the fixtures belong to |
| `input_shape` / `output_shape` | the contract, machine-readable |
| `dtype`, `byte_order` | how to interpret the `.f32` files |
| `method`, `torch_version` | what produced the reference |

## Acceptance criteria

- [x] Fixture generation verifies the model hash before writing anything
- [x] Expected values are produced once and then compared, never recomputed inside the test
- [x] The manifest carries framework and method identity, not just shapes
- [x] A hash mismatch is a hard failure

## Evidence

`models/fixture.json` holds the fields above with model SHA-256
`b1b35f7744705562f63964390c928152340fdc41e7d79bbe558fafaf209168c3` and `torch_version 2.16.0`.
`scripts/generate_reference_fixtures.py` performs the check-then-generate sequence.

## Limit

The Python environment itself is only pinned by `docs/evidence/m0-python-lock.txt`; it is a lock, not a
hermetic container.

**Next:** A03 — Native Runner
