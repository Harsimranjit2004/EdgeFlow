# W6 — Reproducible Host CI

**State:** `done` · **Milestone:** M0 · **Assignments:** A01–A05

W6 makes the host build reproducible and gate-able: fresh build directories per configuration, a
recorded toolchain/dependency identity, verified model fixtures, CTest labels and gates with inventory
checks, a clean Debug / Release / ASan+UBSan / TSan matrix, and a GitHub Actions pipeline with logs and
artifacts. Host CI proves **host** behaviour only — prebuilt ExecuTorch archives are not instrumented
and no mobile-device behaviour is validated.

> Provenance: the five assignments are this repository's proposed sequencing of the workshop; W6 is not
> an upstream canonical catalogue. Contract: ADR-0010 (A01–A05); dependency inventory
> `docs/ci/dependencies.md`; runbook `docs/ci/host-ci.md`.

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Reproducible Configure and Toolchain](A01-reproducible-configure.md) | Fresh dirs, identity report, ET layout detection, negative configure guards | `done` |
| A02 | [Dependencies, Fixtures and Reproducible Inputs](A02-dependencies-and-fixtures.md) | Dependency inventory, fail-closed fixture hash verification, unit tests | `done` |
| A03 | [CTest Suites and Quality Gates](A03-ctest-gates.md) | Labels (`unit`/`conformance`/`integration`, `core`, `requires-*`), `pr`/`full`/`standalone`/`stress` gates, inventory check | `done` |
| A04 | [Debug, Release and Sanitizer Matrix](A04-debug-release-sanitizer-matrix.md) | Clean lanes: Debug, Release, ASan+UBSan combined, TSan separate | `done` |
| A05 | [CI Pipeline, Artifacts and Reporting](A05-ci-pipeline.md) | GitHub Actions workflow (`unit-only`, `host-matrix`), artifacts, reproduction | `done` |

## Files

| Path | Role |
|---|---|
| `scripts/host_identity.sh` | toolchain/dependency/cache identity report |
| `scripts/detect_et_archives.sh` | flat ExecuTorch archive layout detection (explicit overrides) |
| `scripts/verify_fixtures.py`, `tests/test_fixture_verification.py` | fixture integrity + unit tests |
| `scripts/check_test_inventory.py` | CTest discovery gate |
| `scripts/run_host_gates.sh` | `pr` / `full` / `standalone` / `stress` gates |
| `scripts/run_host_matrix.sh` | clean Debug/Release/ASan+UBSan/TSan matrix |
| `scripts/check_ci_guards.sh` | negative configure guards + standalone configure |
| `docs/ci/required-tests.txt`, `docs/ci/required-standalone-tests.txt` | required inventories (40 / 30) |
| `docs/ci/dependencies.md`, `docs/ci/host-ci.md` | inventory + runbook |
| `.github/workflows/host-ci.yml` | CI pipeline |
| `CMakeLists.txt` | `EDGEFLOW_STANDALONE_CORE` option, CTest labels, `FixtureVerificationUnitTests` |
| `docs/decisions/ADR-0010-reproducible-host-ci.md` | the contract |

## Evidence (verified 2026-12-20, macOS arm64, Apple clang 21, CMake 4.3.2)

- Full suite `ctest --test-dir build` → **40 / 40**; `ctest -R EdgeFlow` → 35 / 35
- Fresh matrix lanes `debug`, `release`, `asan-ubsan`, `tsan` → **40 / 40 each**
- Standalone build (`-DEDGEFLOW_STANDALONE_CORE=ON`, no ET/Python) → **30 / 30** (`gate standalone`)
- `gate pr` → 30 core tests; `gate full` → inventory 40 + 40/40
- `check_ci_guards.sh` → missing ET archive, invalid Python and sanitizer conflict rejected; standalone
  configure discovers only the 30 core tests
- `verify_fixtures.py` → model sha256 `b1b35f77…`, 5 fixture pairs verified; `FixtureVerificationUnitTests` 10/10
- Workflow YAML parses (jobs: `unit-only`, `host-matrix`)
- `libedgeflow.dylib`: 21 `ef_*` exports, 0 ExecuTorch symbols; `core/include/edgeflow/` unchanged

## Exit criteria

- [x] Clean configure/build reproducible from recorded toolchain/dependency inputs; second clean dir matches
- [x] CTest discovery matches required inventory; missing test fails the gate
- [x] Fixtures/dependencies hashed or explicitly identified as local inputs; missing/corrupt fails closed
- [x] Debug, Release, ASan+UBSan combined and TSan are distinct clean lanes with honest labels
- [x] Logs/artifacts support local reproduction; host results not presented as device validation
