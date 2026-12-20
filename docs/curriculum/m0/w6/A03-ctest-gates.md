# W6 A03 — CTest Suites and Quality Gates

**State:** `done`

Tests are discoverable, labelled by prerequisite and grouped into gates that fail when a required test
disappears.

## CTest labels (names and behaviour unchanged — ADR-0010 D7)

| Label | Tests |
|---|---|
| `unit` | 21 core unit + 2 Python unit + 2 ET capability/matrix = 25 |
| `conformance` | 9 core C/ABI conformance + `EdgeFlowPredictorExecutorchAbiTest` = 10 |
| `integration` | 3 native python + 2 ET adapter/compat integration |
| `core` | 30 tests needing only the built EdgeFlow core |
| `requires-et` / `requires-model` / `requires-python` | capability markers for gate selection |

## Gates (`scripts/run_host_gates.sh`)

| Gate | Selection | Result on this host |
|---|---|---|
| `pr` | tests without `requires-et`/`requires-model`/`requires-python` | 30 / 30 passed |
| `full` | inventory check (`docs/ci/required-tests.txt`, 40) then complete suite | 40 / 40 passed |
| `standalone` | inventory check (`docs/ci/required-standalone-tests.txt`, 30) then `ctest -L core` | 30 / 30 passed |
| `stress` | `cmake --build --target edgeflow_lifecycle_stress` (manual, 1,000 processes) | manual gate |

`scripts/check_test_inventory.py` reads `ctest --test-dir <dir> -N`, writes the discovered list, and
exits nonzero listing any missing required test. Logs: `gate-pr.log`, `gate-full.log`,
`inventory.log`, `test-list.txt`, `gate-standalone.log`.

## Acceptance criteria

- [x] Labels applied without renaming any test; existing counts verified
- [x] Required inventories for full (40) and standalone (30) builds
- [x] Missing required test fails the gate (inventory check before ctest)
- [x] Gates recorded in `build/ci-logs/` and CI lanes

## Evidence

`gate full passed` (inventory 40, 40/40), `gate pr passed` (30 tests), `gate standalone passed`
(30/30). `ctest -N` label counts: core 30, unit 25, conformance 10, requires-et 8.

**Next:** A04 — Debug, Release and Sanitizer Matrix
