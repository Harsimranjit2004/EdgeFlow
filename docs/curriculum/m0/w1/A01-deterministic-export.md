# W1 A01 — Deterministic Export

**State:** `done`

An exported model that changes run to run makes every later measurement meaningless. The export is
therefore seeded and side-effect free.

## What the export does

| Step | Detail |
|---|---|
| Architecture | TinyCNN: 3×32×32 Float32 in, 10-way logits out |
| Initialization | seeded, so identical weights across runs |
| Mode | evaluation — no dropout, no batch-norm running stats |
| Output | `models/tinycnn.pte` plus the initial input/reference pair |

## Acceptance criteria

- [x] Seeded initialization, recorded in the script
- [x] Evaluation mode explicitly set
- [x] The model hash is recorded and checked before regenerating fixtures
- [x] Re-exporting is a deliberate act, not a side effect of a test run

## Evidence

`scripts/export_tinycnn.py` performs the export; the fixture generator refuses to run against a model
whose SHA-256 does not match `models/fixture.json`. The README warns that exporting may replace the model
file, so the script is reviewed before use.

## Limit

The export depends on the pinned PyTorch version (`2.16.0`) and the pinned ExecuTorch checkout; a
different toolchain can legitimately produce a different `.pte`.

**Next:** A02 — Fixtures and Reproducibility
