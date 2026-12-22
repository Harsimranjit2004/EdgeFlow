# M7 Observability Release Gate Report

**Gate:** M7 — Observability (host/core + additive public C ABI slice)
**Policy / decision:** ADR-0024 · **Evidence:** `docs/evidence/m7/telemetry-gate.json`, `docs/evidence/m7/m7-conformance.log`
**Matrix:** `docs/m7/telemetry-gate-matrix.md` · **Owner / reviewer:** Harsimranjit Singh (repository owner)
**Date:** 2026-12-22 · **Branch:** `main` (merged from `m7-observability`)

## 1. Outcome

**Host arm64 gate: PASS** for the implemented M7 scope. Required C11 conformance
cases **3 / 3 PASS**; unit suite pass (`EdgeFlowTelemetryUnitTest`, schema/privacy,
ring/drop/sampling, histograms/provenance, correlated M5/M6 trace, inspector,
export, paired overhead metrics); full host `ctest` **61 / 61**; public ABI
inventory **101 / 101** (M0 21 + M1 26 + M2 10 + M3 6 + M4 16 + M5 9 + M6 4 +
M7 9 additive functions); public headers runtime-neutral; log privacy scan
pass. **Unverified:** physical Android/iOS/emulator/simulator telemetry overhead,
device retention/performance, Release/sanitizer overhead, M9 fallback telemetry,
external transport/cloud analytics, production inspector UI/mobile facade.

## 2. Evaluated tuple

| Item | Value |
|---|---|
| Source revision | `source_revision.commit` in `docs/evidence/m7/telemetry-gate.json` (`dirty` false required) |
| Platform | macOS arm64 host only |
| Public ABI | ABI v1 additive; 9 `ef_telemetry_*` exports; total inventory 101; no existing symbol/signature/struct changed |
| Schema / privacy | schema v1; 16 closed event codes; fixed typed fields; no raw inputs/outputs/tensors/prompts/embeddings/secrets/user IDs/paths/free-form strings; digest 64 lowercase hex; runtime tokens strict charset; forbidden probes rejected |
| Defaults / bounds | disabled by default; export off by default; ring 16..1024 overwrite-oldest; sampling 1/64 NODE_START only; batch 1..64; histogram 12 buckets (0.1ms..>=1s); min stable samples 20 |
| Instrumentation | M4 session open/execute/evict/close/quarantine/error; M5 admission/task start/complete/cancel; M6 run/node start/end; parent chain run->node->task->session spans, shared run/trace IDs |
| Runtime / model | ExecuTorch 1.5.0+985c1cec host Debug via M4 sessions; tinycnn.pte v1 fixture |
| Golden parity | TinyCNN + scale_bias graph under telemetry: max abs error **1.1920929e-07** (atol 1e-5/rtol 1e-4) |
| Overhead method | paired 60 runs disabled vs enabled on internal two-node pure-op graph through real M5 worker; disabled/enabled ns/run + events/run in metrics; host Debug scheduling noise caveat documented |
| Evidence | `metrics` and `artifacts` map in `docs/evidence/m7/telemetry-gate.json`; no raw model inputs/outputs in log or evidence |

## 3. Matrix summary

All executed rows Pass on host arm64; target/device/out-of-scope rows remain
Unverified/not claimed — see `docs/m7/telemetry-gate-matrix.md`.

## 4. Permitted product statements (bounded)

* EdgeFlow telemetry schema v1 is closed, typed, bounded, versioned and
  privacy-allowlisted: raw inputs/outputs/tensors/prompts/embeddings/secrets,
  user identifiers, arbitrary paths/URLs and free-form caller strings have no
  fields and are rejected when smuggled into token/digest fields.
* Telemetry is disabled by default; disabled hooks/emit return early with zero
  stored records and zero reports; no inference outcome is changed by telemetry
  rejection, sampling, overflow or export failure.
* Local ring storage is bounded (16..1024, overwrite-oldest with explicit
  overflow counter) and optional export is off by default, pull-based,
  batch/rate/buffer-limited, revalidated per record, and emits canonical closed
  key=value lines only; overwritten events are counted as missed.
* Metrics/histograms report separate queue wait, cold/warm session service,
  load and pipeline latency with sample/drop/overflow counts, small-sample
  warnings, conservative p50/p95 upper bounds only at >=20 samples, and
  measured/estimated/unknown provenance (no fabricated values/backend).
* On host arm64, one-way instrumentation correlates real M6 run/node -> M5
  admission/task -> M4 session events by trace/run/span parent IDs; a real
  TinyCNN run kept golden parity 1.1920929e-07, produced cold then warm session
  executions, eviction trace under memory pressure, and failed/deadline run
  traces; inspector/run queries mark missing/dropped evidence incomplete/partial.
* Paired host overhead methodology and results (ns/run, events/run) are
  recorded with caveats; not a device/Release/sanitizer guarantee.

Statements **not** permitted: "verified on Android/iOS/emulators", "zero/stable
overhead percentage on device", "network/cloud telemetry export exists",
"fallback telemetry covered" (M9 not implemented), "production inspector UI or
mobile diagnostics facade exists", "OOM/jetsam prevention", "exact OS memory".

## 5. Remaining risks / follow-ups

1. **Device evidence Unverified** — no physical Android/iOS/emulator/simulator
   telemetry overhead, retention or performance/jetsam runs.
2. **Single active hook sink** — configuring a new telemetry handle replaces
   hooks-based producer sink; old handles remain queryable until destroyed;
   multiple simultaneous active sinks are not supported.
3. **Ring overwrite semantics** — oldest events are overwritten when full;
   export sees missed counts rather than historical retention; long-duration
   saturation/retention behavior on device unverified.
4. **Overhead timing noise** — host Debug paired runs include scheduling noise;
   results prove repeatable methodology/bounded event volume, not a stable
   speedup/overhead claim; Release/sanitizer/device needed for product claims.
5. **Narrow closed schema** — numeric reason taxonomy/no free-form detail; richer
   diagnostics stay in structured error messages, not telemetry; schema changes
   require versioned evolution.
6. **Fallback not instrumented** — M4–M6 contain no fallback mechanism (M9);
   fallback event/trace coverage remains future work and is not claimed.
7. **Export transport out of scope** — core provides privacy-checked pull only;
   network auth/consent/retention/remote transport belongs to app/transport
   policy and is not implemented/tested here.
8. **Mobile facade/UI/M14 packaging** — inspector data model/C ABI only;
   React Native/native diagnostics facade and production UI are out of scope.
