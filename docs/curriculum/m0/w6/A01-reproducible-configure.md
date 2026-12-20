# W6 A01 — Reproducible Configure and Toolchain

**State:** `done`

Clean configure is repeatable and its inputs are recorded: toolchain, generator, dependency paths,
cache settings and build type.

## Decisions (ADR-0010 D2–D5)

- Fresh build directory per lane; a populated directory is never reused across compiler, build type or
  sanitizer flags.
- `scripts/host_identity.sh <out> [build-dir]` records OS/arch, CMake/Ninja, default compilers,
  `.venv` Python + actual torch version, ExecuTorch commit, model/lock hashes, and the cache values
  selecting dependencies (`CMAKE_BUILD_TYPE`, `EDGEFLOW_PYTHON_EXECUTABLE`, `EXECUTORCH_*_LIBRARY`,
  sanitizer options).
- `scripts/detect_et_archives.sh`: default `cmake-out/Debug/` layout or explicit flat-`cmake-out/`
  overrides (recorded, never silent).
- `EDGEFLOW_STANDALONE_CORE=ON` configures without ExecuTorch/PyTorch (unit-only CI); default stays
  strict and fails loudly on missing archives/Python.
- `scripts/check_ci_guards.sh` proves the negative configure cases.

## Acceptance criteria

- [x] Fresh configure passes and cache values point at existing files (`cache-summary.txt` check)
- [x] Missing ET archive → "ExecuTorch runtime library not found"; invalid Python → "Could not locate
      PyTorch headers"; ASan+UBSan with TSan → rejected
- [x] Standalone configure succeeds with `/nonexistent` ET archive and Python paths, discovers only 30
      core tests
- [x] Second clean directory reproduces the same test inventory and results (fresh matrix lanes)

## Evidence

`check_ci_guards.sh`:
`CI guards passed: missing ET archive, invalid Python and sanitizer conflict rejected; standalone configure clean`
Fresh `ci-out/debug` configure + 40/40 suite; identity in `ci-out/debug/logs/identity.txt`.

**Next:** A02 — Dependencies, Fixtures and Reproducible Inputs
