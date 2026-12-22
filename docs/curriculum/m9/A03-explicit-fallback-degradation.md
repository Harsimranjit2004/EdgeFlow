# M9-A03 — Explicit Fallback and Degradation Ladder

**Status:** done (host/core; ADR-0026) · **Tests:** `EdgeFlowReliabilityUnitTest`, `EdgeFlowReliabilityAbiTest`

## Implemented
- Pure `ef_fallback_decide` over declared ordered ladder 1..8 candidates (index0 must be preferred; later preferred steps invalid; unique step ids): each candidate carries step id/kind (preferred/safe/CPU/lower precision/lower quality/alternative model), exact model id/version/variant/digest, runtime, backend, precision, quality rank, semantic-change declaration and owner-verified facts (`compatible` tri-state, trusted, contract_matches, available, stale_snapshot).
- Policy gates: fallback permission (for any index>0), semantic-change permission, quality-reduction permission, optional step mask, minimum quality rank, recovery dwell. Candidate rejection reasons deterministic: stale snapshot, untrusted, contract mismatch, UNKNOWN capability (never optimistic), incompatible, unavailable, quality below floor, step not allowed, missing semantic flag for lower precision/quality/alternative, forbidden downgrade.
- Decision records selected candidate identity + semantic-difference/fallback flags + original trigger status/failure class and rejected candidate indices/reasons; no candidate returns structured failure `selected=0` without inventing substitution; registry identity is not mutated. M1/M3/M8 owners supply compatibility/trust/contract facts.
- `ef_fallback_recovery_decide`: preferred restoration only when preferred eligible, time monotonic, and stable for recovery dwell; pending reports remaining dwell; already-preferred/not-eligible/time-invalid explicit — avoids oscillation.

## Evidence / acceptance
- Unit + C11 preferred incompatible -> approved CPU fallback selected with rejected reasons; semantic/quality downgrade forbidden without permission; unknown capability rejected; step mask/quality floor/fallback permission; no-candidate structured failure; recovery dwell and time invalid; negative control `hidden_fallback` detected.
