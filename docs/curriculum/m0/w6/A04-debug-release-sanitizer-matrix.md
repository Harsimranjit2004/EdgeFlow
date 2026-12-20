# W6 A04 — Debug, Release and Sanitizer Matrix

**State:** `done`

Run clean Debug, Release, combined ASan+UBSan and separate TSan lanes with honest labels and full logs.

## Lanes (`scripts/run_host_matrix.sh` — ADR-0010 D9)

| Lane | Flags | Label |
|---|---|---|
| `debug` | `-DCMAKE_BUILD_TYPE=Debug` | Debug |
| `release` | `-DCMAKE_BUILD_TYPE=Release` | Release (ET archives from cache; defaults are Debug archives unless overridden) |
| `asan-ubsan` | `-DCMAKE_BUILD_TYPE=Debug -DEDGEFLOW_ENABLE_SANITIZERS=ON` | Debug + **ASan+UBSan combined** (EdgeFlow targets; prebuilt ET archives uninstrumented) |
| `tsan` | `-DCMAKE_BUILD_TYPE=Debug -DEDGEFLOW_ENABLE_TSAN=ON` | Debug + TSan (EdgeFlow targets; prebuilt ET archives uninstrumented) |

Each lane: fresh `ci-out/<lane>` → identity → configure (+ flat ET overrides when detected) → cache
summary + missing-path check → build → inventory check → fixture verification → full `ctest` → logs.

## Results (fresh lanes, 2026-12-20, macOS arm64)

| Lane | Tests |
|---|---|
| debug | 40 / 40 passed |
| release | 40 / 40 passed |
| asan-ubsan | 40 / 40 passed |
| tsan | 40 / 40 passed |

Artifacts per lane: `identity.txt`, `configure.log`, `cache-summary.txt`, `build.log`,
`test-list.txt`, `inventory.log`, `fixture-check.log`, `ctest.log`, `gate.txt`.

## Honesty rules

- `asan-ubsan` is one combined run, never counted as two lanes; no standalone ASan-only/UBSan-only lanes.
- Prebuilt ExecuTorch archives are not instrumented; sanitizer evidence covers EdgeFlow targets only.
- Release links the ET archives the cache selects; mixed Debug archives are disclosed, not hidden.
- Sanitizer timings are not compared with Release benchmarks.

**Next:** A05 — CI Pipeline, Artifacts and Reporting
