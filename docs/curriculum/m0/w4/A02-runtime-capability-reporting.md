# W4 A02 — Runtime Capability Reporting

**State:** `done`

Give the resolver a real candidate report: what this ExecuTorch build can prove, with provenance.

## Report (ADR-0007)

| Field | Value |
|---|---|
| `runtime_id` | `executorch` |
| `runtime_version` | CMake `EDGEFLOW_EXECUTORCH_VERSION` (default `1.5.0`) |
| `report_version` | derived: `"<runtime_version>+<commit[0..8]>"` → `1.5.0+985c1cec` |
| `source` | adapter + runtime version + full commit (read from `docs/evidence/m0-executorch-commit.txt`) + "prebuilt Debug archives" |
| `formats["pte"]` | `Supported` — `FileDataLoader` + `Program::load`, `EdgeFlowExecuTorchAdapterTest` |
| `dtypes` | loop `EF_DTYPE_FLOAT32..EF_DTYPE_BOOL` through `is_runtime_supported_dtype`: float32 `Supported`, the rest `Unsupported` with the policy named |
| `operators` | empty map — no approved inventory; every operator lookup is `Unknown` |
| `device_features["cpu"]` | `Supported` — host parity run; `gpu`/`npu`/`dsp` absent → `Unknown` |
| `priority` | `0` |

`make_executorch_capabilities(version, commit)` takes the identity as arguments;
`executorch_runtime_capabilities()` supplies the compiled constants. Returned by value — no cache.

## Acceptance criteria

- [x] Report validates (`validate_runtime_capabilities`)
- [x] Header and implementation contain no ExecuTorch include (test target built without ET include dirs)
- [x] dtype claim tied to `is_runtime_supported_dtype` — drift guard fails if policy moves
- [x] Missing operators/backends stay `Unknown`, never `Unsupported`
- [x] Version or commit change changes `report_version`
- [x] Absent adapter: default `RuntimeCapabilities` is invalid and all lookups are `Unknown`

## Evidence

`EdgeFlowExecuTorchCapabilitiesTest`:
`ExecuTorch capability report test passed: identity, formats, dtype policy, unknown operators, determinism`

**Next:** A03 — Model Requirement Extraction
