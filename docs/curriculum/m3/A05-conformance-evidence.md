# M3-A05 — Adapter Conformance and Compatibility Evidence

**Status:** host arm64 Pass; mobile/Release/sanitizer lanes **Unverified** (ADR-0020)
**Evidence:** `scripts/run_m3_runtime_gate.py` → `docs/evidence/m3/{runtime-gate.json,m3-conformance.log}`
**Report/matrix:** `docs/m3/runtime-gate-report.md`, `docs/m3/runtime-gate-matrix.md`

## Implemented
- Gate requires every machine-readable `M3_CASE` (13 required cases) PASS, both
  unit suites (`EdgeFlowRuntimeAdapterUnitTest`, `EdgeFlowRuntimeCapabilitiesUnitTest`),
  C11 public-ABI conformance (`EdgeFlowRuntimeAbiTest`), full host `ctest`
  **53/53**, public ABI inventory **63/63**, public-header runtime-neutrality
  token scan, and log privacy scan; writes JSON evidence with source revision,
  artifact hashes, metrics, permitted claims and unverified rows.
- Compatibility tuple recorded: tinycnn.pte (sha256/size), model
  tinycnn/version 1/variant fp32, manifest digest, runtime ExecuTorch
  1.5.0+985c1cec host Debug archives, host macOS arm64, tolerance atol 1e-5 /
  rtol 1e-4 (predeclared from M0, never widened).
- Matrix rows: provenance/unknown handling, pinned resolution, golden parity,
  ownership across runs/destroy, unknown operator, stale snapshot, untrusted/
  digest/not-installed/missing blob, adapter/manifest disagreement, stale pin,
  runtime unavailable, repeated lifecycle, negative contracts. Explicit
  **Unverified**: physical Android, physical iOS, Android emulator, iOS
  simulator, Release runtime, sanitizer-instrumented runtime archives, any
  model/operator beyond tinycnn. No TUF/PKI claim; no multi-runtime claim.
- Remaining gaps recorded with owners: M3 host-only execution; mobile facade
  exposure of M1/M2/M3 APIs; physical Android G13/G15 rows; arena configuration
  for large models; no operator inventory extraction; M4 sessions/scheduler
  consumes this adapter lifecycle/capability contract.
