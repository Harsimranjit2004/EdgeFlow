# M7 — Observability

**State:** `done` on host/core + additive public C ABI (ADR-0024, 2026-12-22; physical Android/iOS telemetry overhead Unverified)

Traces, metrics, logs, privacy and telemetry export.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Logging Architecture |  | proposed |
| W2 | Metrics |  | proposed |
| W3 | Distributed Tracing Concepts |  | proposed |
| W4 | Telemetry Privacy |  | proposed |
| W5 | Performance Diagnostics |  | proposed |

## What this milestone must contain

- Span names are a closed enum; attributes are allowlisted and bucketed
- `configHash` and `artifactVersion` are on every span and every result
- Telemetry is off until the app opts in and is deletable at runtime

## Exit criteria

- No input tensor data can reach a log line or a span attribute
- `ef_stats_snapshot` stays lock-free and bounded (≤ 100 µs)
- Trace export round-trips into the inspector without a schema change

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-22)

* Public header: `core/include/edgeflow/ef_telemetry.h` (9 additive exports; total 101); telemetry core `core/src/telemetry/{telemetry_internal.h,telemetry_hub.cpp}`; public wrappers `core/src/api/c_api_telemetry.cpp`; one-way instrumentation hooks in M4 `core/src/session/session_manager.cpp`, M5 `core/src/scheduler/scheduler.cpp`, M6 `core/src/pipeline/pipeline_executor.cpp`.
* Decision record: `docs/decisions/ADR-0024-m7-observability.md` (closed schema/privacy allowlist, disabled default, bounded ring overwrite-oldest, pull export, inspector, host-only claims).
* Assignment docs: [docs/curriculum/m7/README.md](../m7/README.md) (A01–A05).
* Tests/gate: `EdgeFlowTelemetryUnitTest`, `EdgeFlowTelemetryAbiTest` (3 C11 cases incl real TinyCNN M6->M5->M4 correlated trace/eviction/failure/deadline), `scripts/run_m7_telemetry_gate.py`; full host `ctest` 61/61; evidence `docs/evidence/m7/`.
* Gate report/matrix: `docs/m7/telemetry-gate-report.md`, `docs/m7/telemetry-gate-matrix.md`.
* Explicit scope notes: host arm64 only; device/emulator/Release/sanitizer overhead Unverified; M9 fallback telemetry future; no network/cloud transport, analytics, production UI or mobile facade; diagnostic numeric reason taxonomy; single active hook sink; paired overhead methodology recorded with host Debug noise caveat.
