# M7 — Observability

**State:** `planned`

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
