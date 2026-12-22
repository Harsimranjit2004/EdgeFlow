# M7-A01 — Telemetry Schema and Privacy Allowlist

**Status:** done (host/core; ADR-0024) · **Tests:** `EdgeFlowTelemetryUnitTest`, `EdgeFlowTelemetryAbiTest`

## Implemented
- Additive `ef_telemetry.h` (9 exports; inventory 101): versioned config/event/query/validation/snapshot-info/report/inspector/run-inspection/export structs; schema/policy version 1.
- Closed 16 event codes: `RUN_START/END`, `NODE_START/END`, `ADMISSION_DECISION`, `TASK_STARTED/COMPLETE/CANCELLED`, `SESSION_OPEN/EXECUTED/EVICTED/CLOSED/QUARANTINED`, `RESOURCE_PRESSURE`, `ERROR`, `EXPORT_STATUS`.
- Fixed typed fields: monotonic timestamp + non-authoritative wall-clock display; run/node/task/session/trace/span/parent IDs; event flags (COLD/PARTIAL); status/closed reason enum/node state/run status/admission outcome; task class/priority; queue wait/service/duration/load ns; resource estimate bytes + provenance (UNKNOWN/MEASURED/ESTIMATED/CONFIGURED); observed backend (UNKNOWN/CPU/GPU/NPU); output dtype/rank/dims metadata only; `model_digest` empty or 64 lowercase hex; `runtime_id`/`runtime_build` empty or strict `[A-Za-z0-9._:+-]` tokens.
- Privacy denylist enforced structurally and by validator: no raw images/audio/text/prompts/embeddings/tensor values/model outputs/tokens/secrets/user IDs/emails/arbitrary paths/URLs/free-form strings/pointers/callbacks. Validator rejects `/`, `@`, whitespace/newlines, `..`, non-hex/uppercase digests, non-terminated tokens as `FORBIDDEN_PRIVACY` (`EF_INVALID_ARGUMENT`); unknown schema `EF_NOT_SUPPORTED`; over-bound rank/dims `EF_QUOTA/OVER_BOUND`; invalid enums/flags/status `INVALID_FIELD`.
- Default disabled: `enabled=0`, `export_enabled=0`; disabled hooks/emit early-return before validation/storage; disabled handle report/snapshot zeros with no fabricated values; export returns `EF_NOT_SUPPORTED`.
- Record size fixed (no variable-length attributes); sampling/divisor and max record/ring bounds defined (ring 16..1024, sampling 1..64, batch 1..64). Dropped/rejected events counted in bounded counters without telemetry-about-telemetry recursion.

## Evidence / acceptance
- Unit + C11: valid round-trip; privacy probes (paths/emails/prompts/newlines/non-hex/uppercase/overflow/non-terminated); schema/enum/flag/status rejection; disabled emit of invalid event returns OK early and leaves counters zero; report zeros/warnings no fabricated values.
