# W8 — M0 Integration Gate

**State:** `done` — gate executed; recommendation **No-Go for full M0** (physical Android/iOS device
rows Unverified; everything achievable on host/emulator/simulator is Pass). · **Milestone:** M0 · **Assignments:** A01–A05

W8 evaluates the composed M0 system: evidence freeze, a real model run through the public C ABI,
mobile matrix separation (host / emulator-simulator / physical device), failure-resource-lifecycle gate,
and a final go/no-go report. It adds no public ABI: 21 `ef_*` functions, ABI v1, unchanged.

| # | Assignment | Deliverable | State |
|---|---|---|---|
| A01 | [Readiness and Evidence Freeze](A01-readiness-and-evidence-freeze.md) | ADR-0015 (frozen ABI/model/tolerance/runtime, status vocabulary, go/no-go rule), gate matrix | `done` |
| A02 | [Host End-to-End Model Run](A02-host-end-to-end.md) | `test_m0_e2e_client.c` (C11 public headers only, real TinyCNN via real adapter), `test_m0_lifecycle_counters.cpp`, `run_m0_host_e2e.py` → evidence packet; plus the real pretrained face mesh example (`test_facemesh_e2e.c`) | `done` |
| A03 | [Mobile End-to-End Matrix](A03-mobile-matrix.md) | Android emulator API 37 + 34 (3/3 each), iOS simulator probe 10/10, matrix with physical rows Unverified | `done` (device rows unverified) |
| A04 | [Failure, Resource and Lifecycle Gate](A04-failure-resource-gate.md) | Scenario matrix mapped to tests; sanitizer core lane 31/31; handle counters over 100 cycles | `done` |
| A05 | [Final M0 Report and Go/No-Go](A05-final-report-go-no-go.md) | `docs/m0/final-report.md` — gate rows, metrics, open items, No-Go recommendation | `done` |

## Files

| Path | Role |
|---|---|
| `docs/decisions/ADR-0015-m0-integration-gate.md` | evidence freeze + status vocabulary |
| `docs/m0/gate-matrix.md` | G1–G18 claims → evidence → environment → status |
| `docs/m0/host-e2e-report.md` | A02 host run report |
| `docs/m0/mobile-matrix.md` | A03 platform matrix (host / emulator / simulator / device) |
| `docs/m0/failure-resource-gate.md` | A04 scenario matrix |
| `docs/m0/final-report.md` | A05 final report and go/no-go |
| `tests/conformance/test_m0_e2e_client.c` | C11 public-ABI end-to-end gate client |
| `tests/unit/test_m0_lifecycle_counters.cpp` | private registry counters over 100 real-model cycles |
| `scripts/run_m0_host_e2e.py` | evidence packet generator |
| `docs/evidence/w8/` | frozen packet and emulator/simulator/sanitizer/conformance logs |

## Evidence summary (verified 2026-12-20)

- `ctest` **46 / 46**; gate `full` passed (inventory 46); conformance **12 / 12 × 4 lanes**
- Host E2E: `M0 HOST E2E OK` — 10/10 outputs within `atol=1e-5 rtol=1e-4`, `max_abs_error = 2.235e-08`;
  cold load 11.582 ms, cold inference 107.986 ms, warm mean 106.568 ms; backend **unknown**
- Lifecycle: 100/100 cycles, active engine/predictor/buffer/run handles at baseline each cycle
- Android emulator: 3/3 tests on Pixel_7 API 37 and 3/3 on Pixel_7_2 API 34 (bridge; real model Unverified)
- iOS simulator: iPhone 18 Pro iOS 27.3 — 10/10 PASS, `SIMULATOR PROBE OK` (bridge; real model Unverified)
- Sanitizer core lane (ASan+UBSan): 31/31 (EdgeFlow code only; ET archives uninstrumented)
- **Recommendation: No-Go for full M0** — mandatory physical Android/iOS device rows (G15, G16) Unverified

## Exit criteria (W8)

- [x] Acceptance scope, matrix, artifacts, versions and evidence frozen before the run
- [x] Public-ABI end-to-end path exercised with a real model; golden within tolerance; structured errors
- [x] Lifecycle/output ownership/reservations safe; repeated cycles show no unbounded handle growth
- [x] Host, emulator/simulator and physical-device evidence kept in separate columns
- [x] Metrics and runtime/backend status reported with limits
- [x] Final recommendation matches Pass/Fail/Unverified rows (`No-Go` pending physical devices)
- [ ] Physical Android + iOS device feasibility (mandatory) — **Unverified**, assigned to mobile follow-up
