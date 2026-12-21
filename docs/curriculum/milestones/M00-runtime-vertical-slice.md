# M0 — Runtime Vertical Slice

**State:** `done`

Prove that one real model can load, execute and return results through EdgeFlow.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| [W0](../m0/w0/README.md) | Runtime Fundamentals | A01–A06 | `done` |
| [W1](../m0/w1/README.md) | First Inference Pipeline | A01–A08 | `done` |
| [W2](../m0/w2/README.md) | Public C ABI | A01–A12 | `done` (canonical) |
| [W3](../m0/w3/README.md) | Real ExecuTorch Adapter | A01–A09 | `done` |
| [W4](../m0/w4/README.md) | Compatibility Resolver | A01–A06 | `done` |
| [W5](../m0/w5/README.md) | Resource Admission Policy | A01–A06 | `done` |
| [W6](../m0/w6/README.md) | Reproducible Host CI | A01–A05 | `done` |
| [W7](../m0/w7/README.md) | Mobile Device Integration | A01–A05 | `done` (physical-device smoke unverified) |
| [W8](../m0/w8/README.md) | M0 Integration Gate | A01–A05 | `done` — gate executed; closed **Go with owner scope exception** (ADR-0017; Android device rows deferred to M1) |

W0, W1, W3, W4, W5 and W6 are this repository's teaching split of the native/real-runtime half; W2's
catalogue is the one supplied by the handoff. All seven are catalogued with per-assignment pages and
verified evidence — W3 makes `ef_predictor_predict` run the real `models/tinycnn.pte` through
ExecuTorch, W4 decides compatibility from that adapter's evidence without loading a model, W5 accounts,
reserves and admits within a memory envelope, and W6 makes the host build reproducible, fixture-checked
and gated across Debug/Release/ASan+UBSan/TSan lanes.

## What this milestone must contain

- `examples/native/low_level_runner.cpp` loads `models/tinycnn.pte` through ExecuTorch and writes Float32 output
- `models/fixture.json` and `models/reproducibility.json` pin model + input hashes
- `scripts/run_native_parity_suite.py` compares native output to the PyTorch reference at atol 1e-5
- `core/include/edgeflow/ef_*.h` expose the same capability as a versioned C surface

## Exit criteria

- [x] `TinyCNNNumericalParity` passes 5/5 fixture pairs with the contract [1,3,32,32] f32 → [1,10] f32
- [x] `EdgeFlowEngineLifecycleTest` passes 1,000 same-process create/destroy cycles
- [x] Every W2 assignment A01–A12 is `done` and its conformance test is registered in CTest
- [x] The C ABI covers create → predict → submit → run → result → release, with an ABI version gate
- [x] W3: the real ExecuTorch adapter runs `models/tinycnn.pte` through `ef_predictor_predict` and
      `ef_predictor_submit`/`ef_run_*` (parity at atol 1e-5 / rtol 1e-4; `libedgeflow` stays ET-free)
- [x] W4: compatibility resolver decides eligibility from `ModelRequirements` vs `RuntimeCapabilities`
      with tri-state evidence (Unknown never support), deterministic ranking and per-candidate reasons;
      the real adapter metadata resolves to the `executorch` candidate (`1.5.0+985c1cec`)
- [x] W5: resource governor accounts shared/private/estimated/unknown memory, computes an effective
      budget with headroom, reserves atomically, admits with reasons and recommends only unpinned
      evictions; contention/churn/pressure/pinned cases green in the TSan lane
- [x] W6: reproducible host CI — fresh clean Debug/Release/ASan+UBSan/TSan lanes (40/40 each),
      fail-closed fixture verification, labelled gates with required-inventory checks, workflow + logs
- [x] W7: mobile device integration — A01 boundary contract (21 approved functions, host lifecycle
      contract), A02 Android Kotlin/JNI facade (arm64-v8a + x86_64 AAR, 16/16 JVM tests, 2/2 emulator
      instrumentation tests), A03 iOS Swift facade (static CEdgeFlow.xcframework, 20/20 Swift tests,
      simulator compile+link), A04 React Native/Expo TS facade (16/16 host tests, async-only native
      contract), A05 shared C01–C16 contract cases across Kotlin/Swift/TS (`MobileConformanceContractTest`,
      ctest 43/43) with support matrix and W7→W8 handoff; physical-device smoke **unverified** (no
      hardware attached) and listed for W8
- [x] The native lane is gated too: parity, negative input binding and lifecycle smoke all run in `ctest`
- [x] W8: M0 integration gate executed — evidence frozen (ADR-0015), public-ABI real-model E2E green
      (golden within `atol=1e-5 rtol=1e-4`, max abs error 2.235e-08; `ctest` 45/45; conformance
      11/11 × 4 lanes; sanitizer core 31/31), 100-cycle handle counters at baseline, Android emulator
      3/3 × (API 37, API 34), iOS simulator probe 10/10; **final recommendation No-Go** because
      physical Android/iOS device rows and mobile ExecuTorch runtime E2E are Unverified
      (`docs/m0/final-report.md`)

## Pointers

- [M0 workshop catalogue](../m0/README.md)
- [W0 — Runtime Fundamentals](../m0/w0/README.md) · [W1 — First Inference Pipeline](../m0/w1/README.md) ·
  [W2 — Public C ABI](../m0/w2/README.md) · [W3 — Real ExecuTorch Adapter](../m0/w3/README.md) ·
  [W4 — Compatibility Resolver](../m0/w4/README.md) · [W5 — Resource Admission Policy](../m0/w5/README.md) ·
  [W6 — Reproducible Host CI](../m0/w6/README.md) · [W7 — Mobile Device Integration](../m0/w7/README.md) ·
  [W8 — M0 Integration Gate](../m0/w8/README.md)
- `docs/reference/architecture/api-design.md` — the target `ef_*` surface
- `docs/reference/architecture/lifecycle-model.md` — handle and lifecycle states
