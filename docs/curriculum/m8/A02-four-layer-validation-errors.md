# M8-A02 — Four-Layer Validation and Compatibility Errors

**Status:** done (host/core; ADR-0025) · **Tests:** `EdgeFlowContractUnitTest`, `EdgeFlowContractAbiTest`

## Implemented
- Ordered layers: L1 structure/schema (struct size/version/flags/schema/id/version/port counts/duplicates/token names/metadata bounds); L2 static types/shapes/layouts/constraints (dtype/rank/static+bounded dynamic shape/layout/normalization/optionality/semantic/precision/bounds/overflow; request static descriptor mismatches classified L2 before execution); L3 runtime capability compatibility using validated finalized M3 snapshot (pure read-only, no adapter calls; empty/unknown dtype/precision list -> `RUNTIME_UNKNOWN_CAPABILITY` distinct from `UNSUPPORTED_DTYPE`/`UNSUPPORTED_PRECISION`; invalid/unfinalized snapshot rejected); L4 instance values (missing/optional, exact layout — NHWC vs NCHW rejected unless declared op used, byte length, finite/NaN/Inf, numeric bounds, dynamic bounds).
- Validation boundaries: contract validation at spec/etc boundaries; predictor resolution runs L1/L2/L3 and models; every operation/predictor request validates actual values before execution (no validate-once-if-values-vary shortcut); outputs validated against declared output contract before exposure/downstream, plus required downstream contract for operations.
- Deterministic first-error order: binding structure/name checks then contract port order; safe errors `{status, layer, code, port_index, port_name token, field, fixed message}`; no raw payload values or unknown caller strings echoed; failure leaves no partial valid result.
- M6 graph ports remain narrow; M8 contract engine is pure and independent of runtime/session/registry execution state.

## Evidence / acceptance
- Unit + C11: each layer separately and combined; layout mismatch worked example rejected before adapter; NaN/Inf/out-of-bound/missing/optional/byte length/dynamic bounds; multi-error deterministic first error; privacy-safe message scan; output missing/mismatch; runtime unknown/unsupported/precision/snapshot invalid; predispatch adapter-call metric 0.
