# M3 — Runtime Adapter (host/core slice)

**State:** done on host/core + public C ABI (ADR-0020; physical Android/iOS
execution **Unverified** — host arm64 only). **Branch:** merged to `main` (formerly `m3-runtime-adapter`).

M3 connects the M1 registry/compatibility and M2 trust verdicts to one
production runtime behind an internal adapter seam, without changing the
public ABI break or exposing ExecuTorch types.

| Assignment | Page | Result |
|---|---|---|
| A01 Runtime Adapter Boundary and Lifecycle | [A01](A01-runtime-adapter-boundary.md) | Internal `RuntimeAdapter` lifecycle seam + bridge + provider; fake contract tests |
| A02 Runtime Capabilities and Provenance | [A02](A02-capabilities-provenance.md) | Provenance-bearing tri-state capability snapshot, canonical serialization, staleness |
| A03 Model/Runtime Compatibility and Resolver | [A03](A03-compatibility-resolver.md) | Pinned `ef_runtime_resolve_model` over M1 registry + M2 trust verdict + runtime facts |
| A04 Production Runtime Adapter Integration | [A04](A04-production-adapter-integration.md) | ExecuTorch runtime adapter behind the seam; `ef_runtime_predictor_create` on the M0 predictor path |
| A05 Adapter Conformance and Compatibility Evidence | [A05](A05-conformance-evidence.md) | 13 conformance cases, 2 unit suites, gate, report + matrix |

Scope notes:
* Additive public ABI: `core/include/edgeflow/ef_runtime.h` (6 functions; inventory 63).
* M0 public predictor ABI is unchanged; M3 predictors are ordinary `ef_predictor_t`.
* One runtime only: ExecuTorch 1.5.0+985c1cec (host Debug archives already used by M0).
* No operator inventory exists → operator-requiring manifests resolve `PROBE_NEEDED`/`OPERATOR_UNKNOWN`.
* Observed backend is `"unknown"`; configured backend is `"cpu"` (not proof of placement).
* Physical Android/iOS, emulator/simulator, Release runtime, sanitizer runtime and
  models/operators beyond tinycnn remain **Unverified** and are not claimed.
* Not TUF/PKI, not multi-runtime, not sessions/scheduler (M4), not mobile facade work.
* Evidence: `docs/evidence/m3/{runtime-gate.json,m3-conformance.log}`;
  report/matrix: `docs/m3/runtime-gate-report.md`, `docs/m3/runtime-gate-matrix.md`;
  decision record: `docs/decisions/ADR-0020-m3-runtime-adapter.md`.
