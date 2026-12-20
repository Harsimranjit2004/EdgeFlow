# W6 A02 — Dependencies, Fixtures and Reproducible Inputs

**State:** `done`

Make test inputs traceable: required vs optional dependencies, pinned vs environment-provided inputs,
and fail-closed fixture verification that never regenerates a base model in CI.

## Inventory (docs/ci/dependencies.md)

- **Pinned in-repo:** ExecuTorch commit (`docs/evidence/m0-executorch-commit.txt`), Python lock
  (`docs/evidence/m0-python-lock.txt`), model sha256 + contract shapes (`models/fixture.json`),
  five fixture pairs with hashes (`models/reproducibility.json`), required test inventories.
- **Environment-provided, recorded per run:** compiler/CMake/Ninja versions, OS/arch, actual Python and
  torch versions, ET archive paths, git revision/dirty state.
- **Standalone build needs only CMake + C++17 compiler.**

## Fixture verification (`scripts/verify_fixtures.py`)

- `fixture.json`: required keys (`sha256`, `input_shape`, `output_shape`, `dtype`, `byte_order`,
  `method`, `torch_version`), dtype `float32`, byte order `little`, model sha256 matches
  `tinycnn.pte`, `input.f32` = 12288 B, `expected.f32` = 40 B.
- `reproducibility.json`: model hash + every fixture pair (`input`/`expected` sha256).
- Missing/corrupt/malformed → exit code 2 with `fixture verification FAILED: …`.
- CI never regenerates the model or fixtures (`scripts/export_tinycnn.py` / `generate_reference_fixtures.py`
  stay manual, reviewed actions).

## Acceptance criteria

- [x] Valid manifests pass; 5 fixture pairs verified on this host
- [x] Wrong model hash, missing model, wrong input size, missing manifest/key, corrupt fixture all fail
      with actionable messages
- [x] `FixtureVerificationUnitTests` (10 cases, synthetic temp fixtures) registered in CTest
- [x] Matrix lanes run fixture verification before ctest (`fixture-check.log`)

## Evidence

`python3 scripts/verify_fixtures.py`:
`fixture verification passed: model tinycnn.pte sha256 b1b35f77…` / `5 fixture pairs`
`FixtureVerificationUnitTests`: `Ran 10 tests … OK`.

**Next:** A03 — CTest Suites and Quality Gates
