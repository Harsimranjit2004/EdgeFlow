# M9-A01 — Failure Taxonomy and Recovery Matrix

**Status:** done (host/core; ADR-0026) · **Tests:** `EdgeFlowReliabilityUnitTest`, `EdgeFlowReliabilityAbiTest`

## Implemented
- Pure `ef_failure_classify(status, context)` maps stable EdgeFlow statuses plus context (operation boundary, idempotency, side effects, stable code, safe numeric native code, allowlisted native category token, context flags) to 13 failure classes, policy-independent retryability, single cleanup/recovery owner (M1–M8), recovery hint, user action and M7 telemetry reason.
- Boundaries: model import, model verify, resolve model, resolve predictor, session load, resource reserve, queue/admission, execute, output transfer, graph node, graph merge, export, app lifecycle, cleanup; owner mapping is deterministic (M4 owns session/lease/resource/execute/output/cleanup, M5 queue, M6 graph, M3 model resolve, M8 predictor resolve, M7 export, M1 import/lifecycle, M2 verify).
- Operation idempotency explicit (`idempotent`/`compensatable`/`non-retryable`/`unknown`) plus side-effects-possible marking; non-idempotent/unknown never auto-retry; compensatable requires explicit policy and compensation flag.
- Unknown status/class defaults to `UNKNOWN`, no retry/fallback, surface to caller. Fatal invariant flag overrides to `FATAL_INVARIANT`, retryable=0, `SURFACE_FATAL`, flag bit1. Capability-unknown distinct from unsupported; cancellations never retry.
- Privacy: numeric native/stable codes preserved; unsafe native category (paths/spaces/special chars) pruned (flag bit0) and never echoed; no raw inputs/outputs/tokens.

## Evidence / acceptance
- Unit + C11 taxonomy matrix, unknown defaults, fatal override, unsafe native category prune, boundary owner sweep; worked example runtime failure: timeout/runtime classified, retryable only when idempotent, M4 cleanup owner, safe cause.
