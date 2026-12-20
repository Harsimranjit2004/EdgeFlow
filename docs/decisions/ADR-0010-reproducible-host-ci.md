# ADR-0010 — Reproducible host CI (W6-A01…A05)

**Status:** accepted · **Date:** 2026-12-20 · **Scope:** M0 / W6 — Reproducible Host CI
**Assignments:** W6-A01 Configure & toolchain · A02 Dependencies & fixtures · A03 CTest suites &
gates · A04 Debug/Release/sanitizer matrix · A05 CI pipeline, artifacts & reporting

## Context

EdgeFlow builds and tests on a developer host with local ExecuTorch archives, a `.venv`, and gitignored
model fixtures; there is no CI workflow in the repository and no single place that records which
toolchain/dependency inputs a build used. The root CMake configure fails when ExecuTorch archives or
PyTorch are missing, so a hosted CI runner cannot even configure a unit-only build. W6 makes the host
build reproducible, gate-able and reportable — while stating plainly that host CI proves **host
behaviour only** (no mobile device validation; prebuilt ExecuTorch archives are not instrumented).

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | Host CI scope: source/toolchain/build/test behaviour on the host OS/compiler. Not claimed: mobile-device behaviour, instrumentation of prebuilt ExecuTorch archives, OS-level pressure signals | Uninstrumented archives and unavailable hardware must not look covered |
| D2 | Every lane uses a **fresh build directory**; the matrix script removes and recreates `ci-out/<lane>` and never reuses a cache across build type/compiler/sanitizer flags | Stale caches silently keep old flags or dependency paths |
| D3 | `scripts/host_identity.sh <out> [build-dir]` records: UTC timestamp, git revision + dirty flag, OS/arch, CMake/Ninja versions, default C/C++ compiler, `.venv` Python + actual torch version, ExecuTorch commit from `docs/evidence/m0-executorch-commit.txt`, model/lock hashes and — when given a build dir — the CMake cache values selecting dependencies (`CMAKE_BUILD_TYPE`, `EDGEFLOW_PYTHON_EXECUTABLE`, `EXECUTORCH_*_LIBRARY`, sanitizer options) | Every job report names its inputs |
| D4 | New CMake option `EDGEFLOW_STANDALONE_CORE` (default `OFF`) configures only runtime-independent EdgeFlow targets and tests: no ExecuTorch archive checks, no PyTorch/Python lookup, no native runner/experiments/ET adapter. Default stays strict so a normal configure still fails loudly on missing dependencies | Gives the unit-only hosted CI job a real build without heavy dependencies; existing behaviour unchanged |
| D5 | ExecuTorch archive layout detection (`scripts/detect_et_archives.sh`): when the CMake default `cmake-out/Debug/` layout is absent but a flat `cmake-out/` layout exists, the host scripts pass explicit `-DEXECUTORCH_*_LIBRARY` overrides and record them in the cache summary/identity | This host builds ET flat; overrides are explicit and reviewable, never silent |
| D6 | Fixture verification (`scripts/verify_fixtures.py`): fails closed on missing/corrupt files; checks `models/fixture.json` (model sha256, float32/little-endian, contract byte sizes) and `models/reproducibility.json` (every fixture pair hash, model hash). CI never regenerates the model or fixtures. Unit tests: `tests/test_fixture_verification.py` → CTest `FixtureVerificationUnitTests` | Fixture-dependent tests must not run against silently changed inputs |
| D7 | CTest labels (names unchanged): primary `unit` / `conformance` / `integration`; capability `core`, `requires-et`, `requires-model`, `requires-python`. `core` (30 tests) needs only the built EdgeFlow core | Gates can select/exclude by prerequisite without renaming tests |
| D8 | Gates (`scripts/run_host_gates.sh --build-dir D --gate …`): `pr` = all tests without `requires-et`/`requires-model`/`requires-python` (30 core tests); `full` = inventory check against `docs/ci/required-tests.txt` (40 names) then the complete suite; `standalone` = inventory against `docs/ci/required-standalone-tests.txt` (30) then `ctest -L core`; `stress` = manual extended 1,000-process lifecycle target. A missing required test fails the gate (`scripts/check_test_inventory.py`) | Missing tests must not silently pass |
| D9 | Matrix (`scripts/run_host_matrix.sh --lane all|debug|release|asan-ubsan|tsan`): separate clean lanes. `asan-ubsan` is ONE combined `-fsanitize=address,undefined` lane and is labelled "ASan+UBSan combined"; `tsan` is its own lane; Release is labelled as linking whatever ET archives the cache selects (defaults are the Debug archives unless overridden) | Honest labelling; a combined run is not counted as two lanes |
| D10 | CI provider: GitHub Actions (repository is on GitHub). `.github/workflows/host-ci.yml` defines `unit-only` (ubuntu-latest, `EDGEFLOW_STANDALONE_CORE=ON`, gate `standalone`) and `host-matrix` (self-hosted runner labelled `edgeflow-host` carrying the ET archives, `.venv` and local model fixtures, running `scripts/run_host_matrix.sh --lane all`) | Provider path was absent in the source snapshot; committing the workflow adopts it; heavy dependencies stay on a provisioned self-hosted runner |
| D11 | Artifacts per lane under `ci-out/<lane>/logs/`: `identity.txt`, `configure.log`, `cache-summary.txt`, `build.log`, `test-list.txt`, `inventory.log`, `fixture-check.log`, `ctest.log`, `gate.txt`; the workflow uploads them with `if: always()` | A failed job is diagnosable and re-runnable from recorded commands |
| D12 | No public header, exported symbol or `ef_status_t` change; `ci-out/` is gitignored | The ABI stays frozen (ADR-0004) |

## Gate matrix

| Gate | Command | Selection | Excludes |
|---|---|---|---|
| pr | `run_host_gates.sh --gate pr` | `ctest -LE "requires-et\|requires-model\|requires-python"` | ET archives, model fixtures, Python runtime |
| full | `run_host_gates.sh --gate full` | inventory (40) + `ctest` | nothing; requires full local stack |
| standalone | `run_host_gates.sh --gate standalone` | inventory (30) + `ctest -L core` | ET adapter/native/model tests |
| stress | `run_host_gates.sh --gate stress` | `cmake --build --target edgeflow_lifecycle_stress` | not part of default gates (1,000 fresh processes) |

## Proposed names and files

| Path | Role |
|---|---|
| `scripts/host_identity.sh` | D3 identity report |
| `scripts/detect_et_archives.sh` | D5 flat-layout override detection |
| `scripts/verify_fixtures.py`, `tests/test_fixture_verification.py` | D6 fixture integrity |
| `scripts/check_test_inventory.py` | D8 discovery gate |
| `scripts/run_host_gates.sh` | D8 gates |
| `scripts/run_host_matrix.sh` | D9 clean matrix |
| `scripts/check_ci_guards.sh` | D4/D5 negative configure guards |
| `docs/ci/required-tests.txt`, `docs/ci/required-standalone-tests.txt` | required inventories |
| `docs/ci/dependencies.md`, `docs/ci/host-ci.md` | dependency inventory + how-to |
| `.github/workflows/host-ci.yml` | D10 pipeline |

## Platform notes (host, verified 2026-12-20)

- macOS arm64, Apple clang 21, CMake 4.3.2, Ninja 1.13.2: all four fresh matrix lanes pass 40/40.
- Expected support: macOS/Linux with a C++17 compiler and the ExecuTorch checkout; Linux CI is not
  verified in this session.
- Not verified: mobile-device behaviour, OS pressure signals, ET archives instrumented with sanitizers.

## Unresolved

1. Provisioning a Linux self-hosted runner with ET archives (or building ET in CI) is out of scope for
   this session.
2. Standalone ASan-only / UBSan-only lanes are not added; `EDGEFLOW_ENABLE_SANITIZERS` remains the
   documented combined option.
