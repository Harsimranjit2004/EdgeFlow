# W4 A05 — Candidate Resolution and Explanation

**State:** `done`

Rank the eligible candidates deterministically and explain every rejection — or say "no compatible
candidate" with diagnostics.

## Resolution (`resolve_candidates`, ADR-0008 D9–D10)

1. Validate requirements, device profile and every candidate record. Any invalid record → `ok = false`,
   `error = "<field>: …"` (candidate errors prefixed `candidate[<i>]: `).
2. Evaluate every candidate with `evaluate_candidate` (A04).
3. `eligible` = outcome `Compatible` only. `Unknown` is fail-closed and lands in `rejected` with its
   reasons; `Incompatible` likewise.
4. Sort `eligible` and `rejected` by: `priority` descending, then `runtime_id`, `runtime_version`,
   `report_version` ascending.
5. `ok = true` with empty `eligible` means no compatible candidate — never "first registered wins".
6. `describe(ResolutionResult)` prints counts, each eligible/rejected candidate with report version and
   every reason; `!ok` prints `resolution failed: <error>`.

No loading, warming or executing; inputs are not mutated.

## Acceptance criteria

- [x] Zero candidates, one candidate, several candidates, all rejected
- [x] Priority ranking and stable tie-break independent of registration order
- [x] Unknown required fact rejected, not eligible
- [x] Invalid requirements / device / candidate fail with field-named error
- [x] Resolution does not mutate inputs; `describe` is deterministic

## Evidence

`EdgeFlowCandidateResolutionTest`:
`Candidate resolution test passed: ranking, tie-break, rejection reasons, validation, determinism`

**Next:** A06 — Resolver Conformance and Regression
