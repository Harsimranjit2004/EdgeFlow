# M7-A03 — Metrics, Histograms, and Performance Reports

**Status:** done (host/core; ADR-0024) · **Tests:** `EdgeFlowTelemetryUnitTest`, `EdgeFlowTelemetryAbiTest`

## Implemented
- `ef_telemetry_report_t`: schema/policy/config versions, enabled/export flags, partial/small-sample flags, per-event counts, capacity/stored, events seen/accepted/dropped-invalid/overflow/sampled, export counters (batches/records/bytes/rate-limited/missed-overwritten/rejected-invalid), runs started/completed/partial/failed/cancelled/skipped, nodes started/succeeded/failed/cancelled/skipped, admission total/admit/queue/reject, tasks started/completed/failed/cancelled, sessions opens/executions/evictions/closures/quarantines, backend observed unknown/known/last, memory provenance + resource estimate total, last admission/failure/status/reason.
- Five separate latency summaries: `queue_wait` (M5 task completions), `service_cold` and `service_warm` (M4 session executions split by COLD flag), `session_load` (session opens), `pipeline_latency` (run ends).
- Fixed 12 buckets (0.1, 0.5, 1, 2.5, 5, 10, 25, 50, 100, 250, 1000 ms, >=1 s overflow), counts, min/max/total, sample count, dropped sample count, overflow count, provenance MEASURED. p50/p95 are conservative bucket upper bounds only when sample_count >= 20; small/empty samples set warning/zero (`p50/p95=0`) and flags instead of unstable percentiles.
- Provenance preserved: duration hists MEASURED; memory figure ESTIMATED/UNKNOWN/CONFIGURED/MEASURED per event (no fabricated measured value); backend unknown/known counted separately; configured preference not treated as observed backend. Cardinality bounded (no request IDs in aggregates).
- Cold/warm separated; queue wait separated from service; load/compile/first execution not mixed with warm service; small-sample limitations explicit; drops visible in every histogram summary and report flags.

## Evidence / acceptance
- Unit: 20 warm + 2 cold session executions (incl >=1 s overflow), 25 queue samples, 1 load, 20 pipeline completions; asserts bucket/sample/min/max/total/p50/p95 thresholds, cold warning/zero percentiles, overflow count, separation, provenance, backend counts; zero-sample disabled report warns and fabricates nothing.
- C11: synthetic warm/cold/queue/load/run events produce distinct summaries with sample counts/warnings/provenance; real TinyCNN report has >=2 queue samples, cold>=1, warm>=1, memory ESTIMATED, backend unknown>=1, session evictions>=1, runs_failed>=1, nodes_failed/skipped>=1.
