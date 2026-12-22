# M7 — Observability (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0024; physical
Android/iOS telemetry overhead **Unverified** — host arm64 only). **Branch:**
merged to `main` (formerly `m7-observability`).

M7 adds a closed, bounded, privacy-allowlisted telemetry contract with one-way
instrumentation of M4/M5/M6, local ring storage, pull-based optional export,
metrics/histograms with provenance, and read-only inspector queries.

| Assignment | Page | Result |
|---|---|---|
| A01 Telemetry Schema and Privacy Allowlist | [A01](A01-telemetry-schema-privacy.md) | Closed schema v1, validator allowlist/denylist, disabled default |
| A02 Correlated Traces and Lifecycle Instrumentation | [A02](A02-correlated-traces-instrumentation.md) | M4/M5/M6 one-way hooks, parent-child spans, monotonic timings |
| A03 Metrics, Histograms, and Performance Reports | [A03](A03-metrics-histograms-reports.md) | Separate queue/cold/warm/load/pipeline hists, provenance, losses |
| A04 Bounded Sink, Export, and Overhead | [A04](A04-bounded-sink-export-overhead.md) | 16..1024 ring drop-oldest, sampling, rate/batch export, paired overhead |
| A05 Inspector and Observability Conformance | [A05](A05-inspector-conformance.md) | Snapshot/report/inspect/run reconstruction, partial markers, gate |

Additive public ABI: `core/include/edgeflow/ef_telemetry.h` (9 exports;
inventory 101). `ctest` 61/61. Evidence: `docs/evidence/m7/`; report/matrix:
`docs/m7/`. Device telemetry, M9 fallback instrumentation, production UI,
mobile facade and network/cloud export remain Unverified/out of scope.
