# Reproducible host CI — how to run it

Local equivalents of every CI job. All scripts write logs under `ci-out/` (gitignored).

## 1. Record host identity

```sh
bash scripts/host_identity.sh ci-out/identity.txt [build-dir]
```

Records OS/arch, compiler, CMake/Ninja, Python + actual torch, ExecuTorch commit, model/lock hashes
and — with a build directory — the cache values that select Python/ET archives/sanitizer options.

## 2. Verify fixtures

```sh
python3 scripts/verify_fixtures.py
```

Fails closed when `models/tinycnn.pte` or a `.f32` fixture is missing or does not match
`models/fixture.json` / `models/reproducibility.json`.

## 3. Negative configure guards

```sh
bash scripts/check_ci_guards.sh
```

Proves: missing ET archive → "ExecuTorch runtime library not found"; invalid Python → "Could not
locate PyTorch headers"; ASan+UBSan and TSan together → rejected; `EDGEFLOW_STANDALONE_CORE=ON`
configures without ET/Python and discovers only the 30 core tests.

## 4. Standalone unit-only build (unit-only CI job)

```sh
cmake -S . -B ci-out/standalone -DCMAKE_BUILD_TYPE=Debug -DEDGEFLOW_STANDALONE_CORE=ON
cmake --build ci-out/standalone
bash scripts/run_host_gates.sh --build-dir ci-out/standalone --gate standalone
```

## 5. Host quality gates (full build)

```sh
bash scripts/run_host_gates.sh --build-dir build --gate pr     # 30 core tests, no ET/model/Python runtime
bash scripts/run_host_gates.sh --build-dir build --gate full   # inventory (40) + complete suite
bash scripts/run_host_gates.sh --build-dir build --gate stress # manual 1,000-process stress (slow)
```

| Gate | Selection | Requires |
|---|---|---|
| `pr` | core unit + core conformance (30) | built core only |
| `full` | all 40 required tests (inventory checked first) | ET archives, `.venv`, model fixtures |
| `standalone` | 30 core tests (standalone inventory checked first) | built standalone core only |
| `stress` | `edgeflow_lifecycle_stress` target | full build; manual, not a default gate |

A gate fails when a required test from `docs/ci/required-tests.txt` /
`docs/ci/required-standalone-tests.txt` is not discovered.

## 6. Clean Debug / Release / ASan+UBSan / TSan matrix

```sh
bash scripts/run_host_matrix.sh --lane all            # debug, release, asan-ubsan, tsan
bash scripts/run_host_matrix.sh --lane debug          # one lane
```

Each lane recreates `ci-out/<lane>` fresh, configures with its flags, builds, checks the test
inventory, verifies fixtures, runs the full suite, and writes:

`ci-out/<lane>/logs/{identity.txt, configure.log, cache-summary.txt, build.log, test-list.txt,
inventory.log, fixture-check.log, ctest.log, gate.txt}`

Honest labels:

- `asan-ubsan` is one combined `-fsanitize=address,undefined` lane; `tsan` is separate.
- Only EdgeFlow targets are instrumented; the prebuilt ExecuTorch archives are not.
- `release` links the ET archives selected by the CMake cache; the defaults are the Debug archives
  unless `-DEXECUTORCH_*_LIBRARY=…` overrides are provided (a flat `cmake-out/` layout is detected
  and recorded automatically).

## 7. CI workflow

`.github/workflows/host-ci.yml` (GitHub Actions):

| Job | Runner | What it runs |
|---|---|---|
| `unit-only` | `ubuntu-latest` | checkout → standalone configure/build → gate `standalone` → upload logs |
| `host-matrix` | self-hosted, label `edgeflow-host` (needs ET archives, `.venv`, local model fixtures) | checkout with submodules → identity → fixture verification → `run_host_matrix.sh --lane all` → upload logs (`if: always()`) |

The self-hosted runner is required because the ExecuTorch archives, PyTorch environment and model
fixtures are local, gitignored inputs. To reproduce a failed job: use the downloaded artifact's
`identity.txt`, `cache-summary.txt`, and the recorded configure/build/test commands on a checkout of the
same git revision.

## Platform support and exclusions

- Verified on macOS arm64 (Apple clang 21, CMake 4.3.2, Ninja 1.13.2): all four fresh lanes 40/40,
  standalone 30/30, guards green.
- Linux is expected to work with a C++17 compiler but is **not verified in this session**.
- Not covered by host CI: mobile-device behaviour, OS memory-pressure signals, ET archive
  instrumentation, Windows/MSVC.
