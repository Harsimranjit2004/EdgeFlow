# A12 — Conformance Testing

**State:** `done`

Conformance is what makes the ABI a contract: pure-C consumers that exercise every documented guarantee,
including the failure paths, in every build lane.

## The suite

| Binary | File | Proves |
|---|---|---|
| `EdgeFlowPublicHeaderTest` | `tests/conformance/test_public_header.c` | the umbrella header compiles as C11; struct layout and status strings |
| `EdgeFlowTensorLayoutTest` | `tests/conformance/test_tensor_layout.c` | descriptor field order and rank limit |
| `EdgeFlowEngineLifecycleTest` | `tests/conformance/test_engine_lifecycle.c` | create/destroy, transactional failure, 1,000 same-process cycles |
| `EdgeFlowBufferAbiTest` | `tests/conformance/test_buffer_abi.c` | copy-on-create, borrowed view, stale/double release, outliving the engine |
| `EdgeFlowPredictorAbiTest` | `tests/conformance/test_predictor_abi.c` | create/spec/warm/predict, contract mismatch, handle misuse |
| `EdgeFlowRunAbiTest` | `tests/conformance/test_run_api.c` | submit/poll/wait/result/cancel/release, independent result handles |
| `EdgeFlowAbiLayoutTest` | `tests/conformance/test_abi_layout_v1.c` | live headers still match the frozen v1 literals |
| `EdgeFlowAbiFrozenTest` | `tests/conformance/test_abi_frozen_v1.c` | the library still satisfies the frozen v1 headers |
| `EdgeFlowNegativeMatrixTest` | `tests/conformance/test_negative_matrix.c` | every export against null, forged and wrong-type handles |

All nine are `C_STANDARD 11`. None includes a C++ header. The three that need a working predictor
(`predictor`, `run`, `negative matrix`) link one C++ test-support file that registers the fixture
executor, and only that file knows about internals.

## Every export has a success and a failure path

`ef_version`, `ef_abi_version`, `ef_engine_create/destroy`, `ef_buf_create/data/release`,
`ef_predictor_create/warm/input_spec/output_spec/predict/submit/destroy`,
`ef_run_poll/wait/cancel/result/release`, `ef_status_string`, `ef_last_error_message` — 21 functions,
each exercised twice or more across the suite, with `EdgeFlowNegativeMatrixTest` sweeping the failure half
in one place so a new export cannot quietly skip it.

## Does the gate have teeth?

Verified by deliberately breaking a copy of the headers (never the originals): swapping `dtype` and `rank`
in a temporary copy of `ef_types.h` makes `test_abi_layout_v1.c` fail to compile with the intended
`_Static_assert`. A test that cannot fail is documentation, not a gate.

## Run it

```bash
# one lane
ctest --test-dir build -R 'EdgeFlow' --output-on-failure

# every lane, conformance subset only
./scripts/run_conformance.sh

# instrumented lane
cmake -S . -B build-sanitize -DEDGEFLOW_ENABLE_SANITIZERS=ON
./scripts/run_conformance.sh build-sanitize
```

Closed on 2026-12-14: **21/21** in Debug, Release, ASan+UBSan and TSan. Sanitizer scope is honest — the
library and tests are instrumented, the prebuilt ExecuTorch archives are not.

## References

- `docs/reference/testing/test-strategy.md`
- `docs/decisions/ADR-0004-abi-versioning-policy.md`

**Next:** W2 exit → M1 Model Lifecycle
