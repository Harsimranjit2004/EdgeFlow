# EdgeFlow SDK v2 — Host-verified SDK v2 pilot

> **Status:** host-verified SDK v2 pilot slice, **not a universal mobile release**. npm package **`@harsimranjit/edgeflow-sdk@2.0.0` is published** (https://www.npmjs.com/package/@harsimranjit/edgeflow-sdk); GitHub Pages and GitHub Release `sdk-v2.0.0` are live.
> Package identity `@harsimranjit/edgeflow-sdk` is owner-approved for the pilot; license is **MIT** (`LICENSE`). npm scope ownership/authentication is still unconfirmed.
> Npm registry package is published; GitHub Pages and GitHub Release are live. Physical-device checks remain Unverified.
> **Missing device checks (Unverified):** physical Android device, physical iOS device, Expo custom development
> build / React Native native module target, M14 simulator/emulator runs, R8/minification device validation,
> real ExecuTorch mobile runtime, manual browser/screen-reader review. M1–M10 language facade methods are
> **gated**; only the curated M0 workflow is exposed. C ABI remains v1 (151 additive exports); SDK 2.0.0 is
> not ABI 2. Zero-copy, camera/native-buffer claims, M11–M13 and Flutter/Unity/Python SDK targets are out of scope.

- Developer website (19 offline pages; deploy workflow prepared, not yet enabled): `developer-website/` — planned https://harsimranjit2004.github.io/EdgeFlow/
- Release notes, channel inventory, discovery metadata: `docs/releases/`
- W15 readiness gate: `python3 scripts/run_w15_release_gate.py` (evidence `docs/evidence/w15/`)
- M14 SDK gate: `python3 scripts/run_m14_release_gate.py` (evidence `docs/evidence/m14/`)

---

# EdgeFlow native inference runner

This repository contains a TinyCNN-focused C++17 inference runner backed by the locally checked-out ExecuTorch runtime. It is an engineering milestone, not yet a general-purpose SDK.

## Prerequisites

- macOS or Linux with CMake and a C++17 compiler.
- Python environment configured at `.venv/bin/python` with PyTorch and the ExecuTorch export dependencies.
- ExecuTorch source in `third_party/executorch`, with core, runtime, file data loader, portable kernels and portable operator-registration archives built. The root CMake configuration defaults to the Debug archives under `third_party/executorch/cmake-out`.
- The model artifact `models/tinycnn.pte` and binary Float32 fixtures. Model and `.f32` files are ignored by Git in this checkout; generate or obtain these locally.

## Build

Configure and build the runtime dependencies first according to the local ExecuTorch checkout. Then:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The runner links portable kernels and force-loads the portable operator registration archive. If the ExecuTorch archives are elsewhere, set `EXECUTORCH_CORE_LIBRARY`, `EXECUTORCH_RUNTIME_LIBRARY`, `EXECUTORCH_DATA_LOADER_LIBRARY`, `EXECUTORCH_PORTABLE_KERNELS_LIBRARY`, and `EXECUTORCH_PORTABLE_OPS_LIBRARY` at CMake configure time.

## Export and reproducible references

The export implementation is `scripts/export_tinycnn.py`. It creates the seeded evaluation-mode TinyCNN and its initial input/reference artifacts. Review the script before regenerating base artifacts because exporting may replace the model file. Fixture generation checks the model SHA recorded in `models/fixture.json` before producing deterministic input/reference pairs:

```bash
.venv/bin/python scripts/generate_reference_fixtures.py
```

The generated fixture and reproducibility manifests record input/model checksums and framework metadata. Float32 files are interpreted as native little-endian binary on the supported Apple Silicon/Linux test machines; the current runner and Python tools assume this representation. The model contract is input `[1, 3, 32, 32]` Float32 and output `[1, 10]` Float32.

## Native inference and parity

```bash
./build/edgeflow_low_level models/tinycnn.pte models/input.f32 models/actual.f32
.venv/bin/python scripts/verify_numerical_parity.py \
  --expected models/expected.f32 --actual models/actual.f32 \
  --atol 1e-5 --rtol 1e-4
```

The checker compares every element using `abs(actual-expected) <= atol + rtol*abs(expected)`, reports maximum/mean absolute error, RMSE and relative-error diagnostics, and returns nonzero on invalid files or parity failure. Run the deterministic native end-to-end suite with:

```bash
ctest --test-dir build -R 'NumericalParity|TinyCNNNumericalParity|InputBindingNegativeTests' --output-on-failure
```

## Benchmark

A normal three-argument invocation remains supported. Benchmark defaults are 10 warm-ups and 100 measured iterations; explicit configuration and JSON output:

```bash
./build/edgeflow_low_level models/tinycnn.pte models/input.f32 build/actual.f32 \
  --benchmark --warmup 10 --iterations 100 \
  --repeat-input models/input_second.f32 --repeat-output build/repeat.f32 \
  --expected models/expected.f32 --json build/benchmark.json
```

The benchmark loads Program and Method once, rebinds inputs for each iteration, and separates binding, execution, retrieval, copying and end-to-end timings. Latency percentiles use the nearest-rank definition `ceil(p*n)`; standard deviation is population standard deviation. P99 from small samples is indicative only, not robust tail-latency evidence. JSON includes initialization phases, allocator capacity/usage, application-owned buffer sizes and supported RSS snapshots. Temporary allocator usage is measured after execution and is not peak temporary usage. Explicit arena capacities are not total process memory. Timing and RSS are platform/build dependent; use a Release build for performance comparisons and do not compare sanitizer timings with Release timings.

## Sanitizers and lifecycle stress

Configure a separate instrumented build:

```bash
cmake -S . -B build-sanitize -DEDGEFLOW_ENABLE_SANITIZERS=ON
cmake --build build-sanitize --target edgeflow_low_level
ctest --test-dir build-sanitize --output-on-failure
```

This option instruments EdgeFlow native targets with AddressSanitizer and UndefinedBehaviorSanitizer. Prebuilt ExecuTorch static archives are not instrumented unless rebuilt separately with matching sanitizer flags. LeakSanitizer availability depends on platform/toolchain; do not treat its absence as a clean leak result.

Ordinary lifecycle smoke test (three fresh processes) is part of CTest. Extended stress:

```bash
cmake --build build --target edgeflow_lifecycle_stress
```

The extended script runs 1,000 fresh-process initialize/destroy cycles. It exercises process teardown and failure cleanup, but is not a same-process 1,000-cycle leak-accumulation test. RSS growth alone is not proof of a leak because allocators and the OS may retain pages.

## Reproducible host CI

Host build/test gates and the clean Debug / Release / ASan+UBSan / TSan matrix are scripted (see
`docs/ci/host-ci.md` and ADR-0010):

```bash
python3 scripts/verify_fixtures.py                          # fail-closed fixture hash check
bash scripts/check_ci_guards.sh                             # negative configure guards + standalone config
bash scripts/run_host_gates.sh --build-dir build --gate full  # required inventory (40) + full suite
bash scripts/run_host_matrix.sh --lane all                  # fresh clean lanes under ci-out/
```

A unit-only configure without ExecuTorch/PyTorch is available with `-DEDGEFLOW_STANDALONE_CORE=ON`
(30 core tests). `.github/workflows/host-ci.yml` runs the standalone job on a hosted runner and the full
matrix on a self-hosted runner that carries the local ExecuTorch archives, `.venv` and model fixtures.
Host CI proves host behaviour only; prebuilt ExecuTorch archives are not instrumented.

## Example: face mesh on iPhone

A complete example lives in [`examples/facemesh-rn-app/`](examples/facemesh-rn-app/README.md)
(write-up: [`docs/examples/face-mesh.md`](docs/examples/face-mesh.md)): the real pretrained MediaPipe
Face Mesh (468 landmarks, Apache-2.0) exported to ExecuTorch via
`scripts/export_facemesh.py`, gated on host through the public C ABI
(`EdgeFlowFaceMeshE2eTest`, max abs error 1.6e-4), and run on a physical iPhone 18 Pro (iOS 27.0.1)
both through the EdgeFlow React Native SDK facade and as a native live camera view at ~21 fps with
presence 1.000 (`docs/evidence/w8/ios-device-native-live-filter.png`).

## Expected behavior and limitations

Successful inference writes ten Float32 values (40 bytes) to the requested output path. The runner validates the TinyCNN-specific input/output contract and currently reports a deprecated `Method::get_input()` API warning in some ExecuTorch versions; the call is used to verify memory-planned input copying. Model/operator coverage, binary endianness assumptions, memory estimates, and benchmark environment data are specific to this checkout. No public C ABI, asynchronous scheduler, compatibility resolver, or general model-admission layer is provided yet.

Troubleshooting: verify model/input sizes and fixture manifest hashes; ensure portable operator registration was force-loaded; inspect configured archive paths; use a fresh output path (CTest does this automatically); and run the parity checker separately to distinguish runner failure from numerical mismatch.
