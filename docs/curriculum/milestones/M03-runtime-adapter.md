# M3 — Runtime Adapter

**State:** `done` on host/core + public C ABI (ADR-0020, 2026-12-22; physical mobile execution Unverified)

Runtime abstraction, compatibility resolution, capabilities and error mapping.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Runtime Adapter Architecture |  | proposed |
| W2 | Runtime Discovery |  | proposed |
| W3 | Runtime Compatibility |  | proposed |
| W4 | Backend Selection |  | proposed |
| W5 | Runtime Error Mapping |  | proposed |
| W6 | Adapter Conformance |  | proposed |

## What this milestone must contain

- `ExecutionInterface` is the internal seam every runtime implements
- Capacity is described as constraint sets plus an observed read-back, never as a forced backend
- Vendor errors map into the EdgeFlow status/code taxonomy with the vendor number preserved

## Exit criteria

- A second adapter passes the same adapter conformance suite as the first
- Unsupported dtype/op is reported before execution, not as a crash
- `native_code` survives into the error value seen by the caller

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-22)

* Public header: `core/include/edgeflow/ef_runtime.h` (6 additive exports; total 63).
* Internal seam: `core/src/adapter/runtime_adapter.h`, `runtime_provider.h/.cpp`,
  `runtime_adapter_bridge.h/.cpp`; runtime: `core/src/runtime/runtime_capabilities.h/.cpp`;
  public wrappers: `core/src/api/c_api_runtime.cpp`; production adapter:
  `core/src/adapter/executorch/executorch_runtime_adapter.{h,cpp}`,
  `executorch_capabilities_snapshot.cpp`, `register_runtime.{h,cpp}`.
* Decision record: `docs/decisions/ADR-0020-m3-runtime-adapter.md`.
* Assignment docs: [docs/curriculum/m3/README.md](../m3/README.md) (A01–A05).
* Tests/gate: `EdgeFlowRuntimeAdapterUnitTest`, `EdgeFlowRuntimeCapabilitiesUnitTest`,
  `EdgeFlowRuntimeAbiTest` (13 cases), `scripts/run_m3_runtime_gate.py`; full host
  `ctest` 53/53; evidence `docs/evidence/m3/`.
* Gate report/matrix: `docs/m3/runtime-gate-report.md`, `docs/m3/runtime-gate-matrix.md`.
* Explicit scope notes: host arm64 only; physical Android/iOS, emulator/simulator,
  Release/sanitizer runtime and models beyond tinycnn Unverified; operator inventory
  unknown; observed backend unknown; no multi-runtime, TUF/PKI or facade exposure.
