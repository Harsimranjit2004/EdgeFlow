# ADR-0007 — ExecuTorch runtime capability report (W4-A02)

**Status:** accepted · **Date:** 2026-12-19 · **Scope:** M0 / W4 — Compatibility Resolver
**Assignment:** W4-A02 — Runtime Capability Reporting

## Context

W4-A01 froze the resolver vocabulary (`model_requirements`, `RuntimeCapabilities`, `DeviceProfile`,
`Evidence`). The resolver cannot decide anything until some candidate actually reports what it can do.
Today nothing does: `ExecutionInterface` has no `capabilities()` method, `is_runtime_supported_dtype()`
in `core/src/tensor/dtype.cpp` is a core policy predicate (true only for `EF_DTYPE_FLOAT32`), and the
only ExecuTorch-specific knowledge lives in `core/src/adapter/executorch/`.

This ADR defines the one capability report M0 ships: the ExecuTorch adapter's report, in EdgeFlow-owned
types, with provenance on every fact and **only claims backed by a test or an explicit policy
function**. It is a free function — `ExecutionInterface` is not extended (ADR-0005 D1).

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | The report is `edgeflow::compat::RuntimeCapabilities` (A01 types). No new struct, and no ExecuTorch header or type appears in `executorch_capabilities.h` | One vocabulary for every candidate; the report is runtime-neutral at its boundary |
| D2 | Runtime identity comes from the build: `runtime_id = "executorch"`, `runtime_version` from CMake `EDGEFLOW_EXECUTORCH_VERSION` (default `"1.5.0"`, the pinned `release/1.5` submodule), commit from `docs/evidence/m0-executorch-commit.txt` read at configure time (`EDGEFLOW_EXECUTORCH_COMMIT`) and passed as compile definitions to the adapter target | Identity is a build fact; the recorded evidence file is the single source of truth for the commit |
| D3 | `report_version` is derived, not hand-maintained: `"<runtime_version>+<commit[0..8]>"` (e.g. `1.5.0+985c1cec`) | A runtime version or commit change cannot silently keep an old report — stale reports are visible |
| D4 | `source` names the adapter, runtime version, the full commit, and that the archives are the prebuilt Debug build | A reader can reproduce which binary produced the claim |
| D5 | **dtypes**: for every `ef_dtype_t` from `EF_DTYPE_FLOAT32` to `EF_DTYPE_BOOL`, `Supported` iff `is_runtime_supported_dtype(dtype)` is true; known policy-false dtypes are `Unsupported` with the policy function named as source | Ties declaration to policy so drift is a test failure (drift guard), not a doc update |
| D6 | **formats**: `"pte"` = `Supported`, source names `FileDataLoader` + `Program::load` and `EdgeFlowExecuTorchAdapterTest`; no other format key | The `Unknown` answer for any other format comes from A01's lookup rule, not from a guessed "all formats" |
| D7 | **operators**: empty map | There is no approved operator extraction/inventory in M0. A linked portable-kernels archive does not prove any given operator executes; every operator lookup stays `Unknown` |
| D8 | **device_features**: `"cpu"` = `Supported`, source names the host parity run; `gpu`, `npu`, `dsp` are **absent** from the map | The adapter can prove host CPU execution; it cannot prove absence of other backends — absent means `Unknown`, never `Unsupported` |
| D9 | `priority = 0` | Ranking policy belongs to W4-A05 |
| D10 | There is no all-capable default: a default-constructed `RuntimeCapabilities` fails `validate_runtime_capabilities` (empty `runtime_id`) and every lookup on it is `Unknown`. An absent adapter contributes no candidate | Fail-closed: missing adapter is not "supports everything" |
| D11 | The report is built by `make_executorch_capabilities(runtime_version, commit)`; `executorch_runtime_capabilities()` calls it with the compiled constants. The record is returned by value on every call (no static cache) | Tests can prove that a version/commit change changes `report_version`; no stale process-wide state |

## Capability report — evidence table

| Capability | State claimed | Source string (recorded in the `Evidence`) | Re-checked by |
|---|---|---|---|
| runtime identity | `executorch` / `1.5.0` / `1.5.0+985c1cec` | build configuration + `docs/evidence/m0-executorch-commit.txt` | CMake configure; `EdgeFlowExecuTorchCapabilitiesTest` |
| artifact format `pte` | `Supported` | `FileDataLoader` + `Program::load` path, `EdgeFlowExecuTorchAdapterTest` | `EdgeFlowExecuTorchAdapterTest`, `EdgeFlowPredictorExecutorchAbiTest` |
| dtype `float32` | `Supported` | `is_runtime_supported_dtype` + `EdgeFlowExecuTorchAdapterTest` parity run (`models/tinycnn.pte`) | drift guard in the capability test; parity test |
| dtype `float16`, `int8`, `uint8`, `int32`, `int64`, `bool` | `Unsupported` | current core dtype policy: `is_runtime_supported_dtype()` is true only for float32 | drift guard in the capability test |
| any operator name | `Unknown` (no key) | `lookup_operator` synthesizes "<runtime_id> report <report_version> does not cover operator <name>" | `EdgeFlowCompatibilityResolverTest` (A01 lookup rule) |
| device feature `cpu` | `Supported` | host parity run of the portable kernels (`EdgeFlowExecuTorchAdapterTest`) | `EdgeFlowExecuTorchAdapterTest` (host lane) |
| device features `gpu`, `npu`, `dsp` | `Unknown` (no key) | lookup synthesizes the missing-coverage source | capability test asserts `Unknown`, not `Unsupported` |

### Explicitly not claimed

* That a model loads, warms or runs correctly — W3 (`EdgeFlowExecuTorchAdapterTest`,
  `EdgeFlowPredictorExecutorchAbiTest`).
* That memory fits — W5 resource admission; arena sizes are adapter configuration, not capability.
* That any operator executes, or that all ExecuTorch backends are available — no evidence exists.
* That every non-float32 dtype can never run — `Unsupported` here is **current core dtype policy** for
  this build, not a property of ExecuTorch; a future tested adapter capability may change the decision.

## Unknown and unverified facts

| Fact | Why unknown | Owner |
|---|---|---|
| operator support inventory | no approved extraction/tooling exists in M0 | W4-A03+ / later tooling |
| `gpu`, `npu`, `dsp` availability | adapter runs host CPU only; no device probing in W4 | device integration workshops |
| other model formats | only `.pte` is consumed by the adapter | M3 |

## Proposed names and files (internal; none in a public header)

| Path | Symbols | Role |
|---|---|---|
| `core/src/adapter/executorch/executorch_capabilities.h` | `executorch_runtime_capabilities()`, `make_executorch_capabilities(runtime_version, commit)` | the report API (ET-free header) |
| `core/src/adapter/executorch/executorch_capabilities.cpp` | constants `EDGEFLOW_EXECUTORCH_VERSION` / `EDGEFLOW_EXECUTORCH_COMMIT` with fallbacks `"1.5.0"` / `"unknown"`; loops `EF_DTYPE_FLOAT32..EF_DTYPE_BOOL` through `is_runtime_supported_dtype` | builds the record |
| `tests/unit/test_executorch_capabilities.cpp` | `EdgeFlowExecuTorchCapabilitiesTest` | validation, identity, drift guard, unknown operators, device features, determinism, build-identity sensitivity, absent-adapter check |

The test target compiles `executorch_capabilities.cpp`, `compatibility.cpp`, `tensor/dtype.cpp` with
`core/src` + `core/include` only — **no ExecuTorch include directories** — so the report can never
grow an ET dependency unnoticed.

## Scope of W4-A02

**In:** ADR-0007, the capability provider, CMake build-identity plumbing (version variable + commit read
from the evidence file), and the unit test above.

**Out:** candidate enumeration/ranking (A05), requirement extraction (A03), comparison predicates (A04),
the conformance matrix (A06), any change to `ExecutionInterface`, `Engine`, `Predictor`, the C ABI or
`core/include/edgeflow/`.

## Done when

`EdgeFlowExecuTorchCapabilitiesTest` is green in `build`, `build-release`, `build-sanitize` and
`build-tsan` (`ctest -R EdgeFlow` 26/26 each; full suite 30/30 in `build`), the two W3 ExecuTorch tests
are still green, `libedgeflow.dylib` still exports the same 21 `ef_*` symbols with 0 ExecuTorch
symbols, and the capability header/implementation contain no ExecuTorch include.

## Unresolved policy questions

1. Whether `cpu` should be a device feature or a backend field — A01 has one `device_features` map, so
   M0 records it there; revisit if a backend concept lands.
2. Whether a future adapter should report `Unsupported` for operators absent from a known kernel list
   or keep them `Unknown` — M0 keeps `Unknown` until an approved inventory exists.
