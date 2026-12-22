# M6-A05 — Conditional Branches and Failure Policies

**Status:** done (host/core; ADR-0023) · **Tests:** `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest`

## Implemented
- Conditions: declared INT32 rank-1 shape [1] metadata on CONDITION edges with `TRUE`/`FALSE`; value must be 0 or 1; invalid predicate -> node FAILED `predicate_type_error` (`EF_INVALID_ARGUMENT`), run FAILED, no output. No arbitrary expression/script evaluation.
- Branch states: selected/ready, unselected `SKIPPED condition_not_selected`, upstream failed/cancelled/skipped propagation, all outputs skipped -> run `SKIPPED` (EF_OK, no output), cancelled, failed. Branch states reach explicit terminal; merges evaluate deterministic declared port order; `allow_skipped` tolerates skipped branch inputs only, never failed ones; all-inputs-skipped aggregate skipped.
- Failure policies per node (0=inherit graph default): `fail_fast` cancels active/queued M5 tasks, marks pending `SKIPPED fail_fast`, run FAILED; `allow_independent` lets independent branch finish, dependents of failed node `SKIPPED upstream_failed`, run FAILED with no outputs; `tolerate` yields explicit `PARTIAL_SUCCESS` only when an independent terminal output succeeded, otherwise FAILED (e.g. selected conditional branch fails -> merge skipped upstream_failed -> FAILED, not empty partial success).
- No automatic retries or silent fallback to different model variant/identity: unit asserts each node submitted at most once; no retry config exists; model pins immutable.
- Deadlines/cancellation propagate via M5: queued cancel immediate, in-flight pending until safe boundary without kernel interruption claims; partial outputs from failed/cancelled branches never reported as complete; terminal output ownership only on COMPLETED/PARTIAL_SUCCESS.

## Evidence / acceptance
- Unit: true/false branch selects; unselected branch skipped; merge sum equals selected branch; all branches skipped run SKIPPED; predicate value 2 failed; fail-fast cancellation/skip; allow-independent branch completion; tolerate partial success output only; selected branch failure -> merge skipped/run FAILED; no retry (submission count 1 per node); cancellation/deadline terminals.
- C11: conditional true/false merge executes via M5 with expected outputs and skipped node states; predicate error returns EF_INVALID_ARGUMENT and FAILED; pre-expired deadline returns EF_TIMEOUT/DEADLINE_EXCEEDED.
