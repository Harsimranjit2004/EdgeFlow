# ADR-0024 — M7 Observability (Closed Telemetry, Bounded Sink, Inspector)

**Status:** accepted (owner-supplied M7 assignment guides; roadmap M7 = Observability) · **Date:** 2026-12-22 · **Owner:** Harsimranjit Singh
**Extends:** ADR-0021 (M4 sessions/accounting), ADR-0022 (M5 scheduler), ADR-0023 (M6 model-call DAG)

## Decisions

### Default state, privacy and schema boundary (A01)

* Telemetry is **disabled by default** (`enabled=0`, `export_enabled=0`). Disabled hooks/emit return early via an atomic check before validation, locking, allocation or storage; a disabled handle exists only for zero-valued inspection/report queries. Local bounded telemetry requires explicit configuration; export requires separate explicit `export_enabled=1` (pull-based only; no network/cloud transport, analytics or mobile UI are added).
* Closed schema v1 (`core/include/edgeflow/ef_telemetry.h`; 9 additive exports; inventory 101): 16 fixed event codes (`RUN_START/END`, `NODE_START/END`, `ADMISSION_DECISION`, `TASK_STARTED/COMPLETE/CANCELLED`, `SESSION_OPEN/EXECUTED/EVICTED/CLOSED/QUARANTINED`, `RESOURCE_PRESSURE`, `ERROR`, `EXPORT_STATUS`), fixed numeric typed fields, bounded enum/status/reason codes, bounded correlation IDs (run/node/task/session/trace/span/parent), monotonic timestamp + separate non-authoritative wall-clock display field, queue/service/duration/load times, resource estimate + provenance, observed backend (UNKNOWN unless evidence), output metadata (dtype/rank/dims only), and two allowlisted tokens (`model_digest` empty or 64 lowercase hex; `runtime_id`/`runtime_build` empty or strict `[A-Za-z0-9._:+-]` bounded tokens).
* Explicitly forbidden by construction and validator: raw images/audio/text/prompts/embeddings/tensor values/model outputs, tokens/secrets/credentials/user identifiers/emails, arbitrary filesystem paths/URLs, free-form caller strings, pointers/callbacks/handles into execution owners. Privacy probes reject `/`, `@`, whitespace/newlines, `..`, non-hex/uppercase digests, non-NUL-terminated tokens (`EF_INVALID_ARGUMENT` / `FORBIDDEN_PRIVACY`).
* Schema versioning: event/config/query/validation/snapshot-info/report/inspector/run-inspection/export structs carry struct_version; unsupported event schema -> `EF_NOT_SUPPORTED/UNSUPPORTED_SCHEMA`; unknown flags/reserved fields rejected; no silent field growth. Each field has fixed owner/type/unit/bounds/privacy category in ADR/curriculum tables.

### Correlated traces and lifecycle instrumentation (A02)

* One-way hooks in `core/src/telemetry/` (global active hub; disabled atomic fast path). Instrumentation emits after owner locks are released and copies fixed stack events; the sink holds no execution object handles, invokes no callbacks, and never changes a decision/result. Missing/late/dropped events are reported as partial/incomplete, never fabricated.
* Instrumented owner boundaries:
  * **M4** `SessionManager::open` (`SESSION_OPEN` incl load time + estimated model/runtime bytes; pool hit opens with 0 load), `Session::execute` (`SESSION_EXECUTED` with measured service time, COLD flag on first execution after load, model/runtime identity, output dtype/rank/dims metadata, resource estimate ESTIMATED; quarantined state transition event), `request_close` (`SESSION_CLOSED`), `quarantine` (`SESSION_QUARANTINED`), `apply_memory_pressure` (`SESSION_EVICTED` per closed candidate + `RESOURCE_PRESSURE` event).
  * **M5** `Scheduler::submit` (`ADMISSION_DECISION` with outcome, stable reason mapping, task class/priority, resource estimate ESIMATED, status; locked before emit), worker start/completion (`TASK_STARTED`, `TASK_COMPLETE` with queue wait and service time, status/cancel reason), cancellation (`TASK_CANCELLED` queued/running). Task telemetry correlation fields (run/trace/parent span/node) are carried internally from M6; task span id becomes parent for M4 session events via thread-local context set only around worker execution and cleared afterwards.
  * **M6** `PipelineRun::execute` (`RUN_START`, per-node `NODE_START`/`NODE_END` with node state/status/reason, node queue wait/service, output metadata, model digest/runtime tokens, resource estimate ESTIMATED; `RUN_END` with run status/status/reason/duration/partial flag). Parent-child chain: run span -> node span -> M5 task span -> M4 session span, all sharing trace_id/run_id.
* Monotonic `steady_clock` durations for all timing; wall clock is display-only. Queue wait (M5 tasks) and service time (M4 session/worker) are captured in separate fields/histograms; cold vs warm service separated; load and pipeline latency separate.
* No per-tensor/per-value spans; fixed event set with deterministic 1/N sampling option (applies only to NODE_START, default divisor 1). Invalid/dropped events increment bounded counters; no synchronous retry.

### Metrics, histograms and performance reports (A03)

* Report (`ef_telemetry_report_t`) carries schema/policy/config versions, enabled/export flags, per-event counts, records capacity/stored, events seen/accepted/dropped-invalid/overflow/sampled, export counters (batches, records, bytes, rate-limited, missed-overwritten, rejected-invalid), run/node/admission/task/session/backend counters, resource estimate total + memory provenance, last admission/failure/status/reason, and five separate latency summaries: `queue_wait`, `service_cold`, `service_warm`, `session_load`, `pipeline_latency`.
* Histograms: fixed 12 bucket upper bounds (0.1, 0.5, 1, 2.5, 5, 10, 25, 50, 100, 250, 1000 ms, >=1 s overflow bucket), per-bucket counts, min/max/total, sample count, global dropped-sample count, overflow count, provenance MEASURED. p50/p95 are conservative bucket upper bounds computed only when `sample_count >= 20`; smaller/empty samples set warning/zero rather than presenting unstable percentiles. Unknown/estimated values are never coerced to zero/measured: missing samples show warning/empty flags; resource memory provenance is ESTIMATED/UNKNOWN/CONFIGURED/MEASURED as recorded; backend counts distinguish observed vs unknown (configured preference never treated as observed).
* Cardinality is fixed (no run/request ID labels in aggregates; IDs only in bounded event ring).
* Telemetry overhead measured with paired runs (same workload/host disabled vs enabled; 60 runs each; events/run and ns/run recorded in evidence; host Debug timings include scheduling noise, so evidence reports methodology and raw values rather than a stable speedup/overhead percentage).

### Bounded sink, export and overhead (A04)

* Ring buffer capacity 16..1024 records fixed at configure; preallocated only when enabled. Full policy: **overwrite/drop oldest**, retain newest window, increment `dropped_overflow` (plus `dropped_sampled` and `dropped_invalid` separately); `partial_evidence` flagged in snapshot/report/inspector/run-inspection. No hidden loss, no unbounded storage.
* Hot-path emission is bounded/non-blocking: fixed event copy, short sink mutex, no formatting/network/disk/user callback on inference threads; all owner instrumentation emits outside owner locks. Disabled path is an atomic early return.
* Export is optional and off by default; pull-based (`ef_telemetry_export_pull`) so no background thread or blocking transport exists in core. Bounded batch (1..64), rate limit `export_min_interval_ns` (`EF_BUSY` + bounded counter), buffer-size enforced (`EF_QUOTA`, no partial record write), records revalidated against closed schema/privacy allowlist before formatting, canonical closed `key=value` lines only (no payload/free-form strings), export cursor detects overwritten/unexported records (`export_missed_records`). No retry queue/backoff state; slow/unavailable exporter cannot block inference and is the caller's transport concern.
* Shutdown/disable clears active hook pointer (atomic disabled), old handles remain invalid tokens; export/inspection on stale handle -> `EF_INVALID_HANDLE`.

### Inspector and observability conformance (A05)

* Public read-only queries: `ef_telemetry_snapshot` (bounded ring copy oldest->newest with run/trace/event filters, returned/total/partial/incomplete info), `ef_telemetry_report` (metrics/perf distributions), `ef_telemetry_inspect` (health/provenance/latest run/failure/backend/memory/eviction/export flags), `ef_telemetry_inspect_run` (run start/end, node/task/session counts, terminal statuses, pipeline duration, incomplete/partial markers). No query mutates runtime/scheduler/session state or holds live pointers.
* Unknown/estimated/partial displayed honestly: memory provenance, backend unknown vs known, missing start/end -> incomplete, dropped evidence -> partial evidence, no fabricated spans. Fallback is not implemented in M4–M6 and is not claimed/displayed; M9 will extend instrumentation.
* Unit `tests/unit/test_telemetry.cpp`: schema/validation/privacy probes, disabled early return/zeros, ring overwrite/sampling/counters, snapshot filters/incomplete, histogram buckets/percentiles/small-sample/overflow/provenance, paired overhead measurement, real M5/M6 correlated trace with parent-span chain, rejection/failure trace, inspector/run reconstruction.
* C11 `tests/conformance/test_telemetry_abi.c`: config/disabled/schema/privacy, ring/report/export rate/batch/missed lines, and real TinyCNN graph through M6->M5->M4 with cold/warm session events, eviction via memory pressure, failed predicate and DEADLINE_EXCEEDED run traces, golden parity 1.1920929e-07.
* Gate `scripts/run_m7_telemetry_gate.py`: requires 3/3 M7_CASE PASS, overhead metrics present, ctest 61/61, ABI inventory 101/101, header runtime-neutrality, privacy scan, clean source revision; evidence `docs/evidence/m7/{telemetry-gate.json,m7-conformance.log}` (IDs/states/reasons/digests/timings only; no raw inputs/outputs).

## Consequences / risks

* Telemetry is a process-wide active sink; configuring a new handle replaces hooks for hooks-based producers while old handle tokens remain independently queryable until destroyed. Multiple simultaneous active sinks are not supported (single app-wide policy boundary).
* Ring loss is explicit; export pull only reads what remains in the window; overwritten records are counted as missed, not retained. Long-duration device retention/saturation behavior is Unverified.
* Timings are host Debug measurements; paired overhead methodology is repeatable but noisy and not a device/Release/sanitizer guarantee.
* Hooks add small stack event construction when enabled; all heavy formatting/export/query work occurs outside inference paths.
* M4/M5/M6 instrumentation covers the implemented host/core slices; M9 fallback/retry events, mobile facade/inspector UI, external transport/analytics and device telemetry evidence are out of scope/Unverified.
* Event fields intentionally omit arbitrary detail strings; reason taxonomy is numeric/closed, so rich human diagnostics remain in `ef_last_error_message`/structured errors, not telemetry.

## Evidence / references

* ADR-0021/0022/0023; `docs/curriculum/m7/README.md` (A01–A05); `docs/m7/telemetry-gate-report.md` + `telemetry-gate-matrix.md`; milestone `M07-observability.md`.
* Tests/gate: `EdgeFlowTelemetryUnitTest`, `EdgeFlowTelemetryAbiTest`, `scripts/run_m7_telemetry_gate.py`.
