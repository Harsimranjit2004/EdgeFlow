# ADR-0008 — Compatibility rules, candidate resolution and conformance (W4-A03…A06)

**Status:** accepted · **Date:** 2026-12-19 · **Scope:** M0 / W4 — Compatibility Resolver
**Assignments:** W4-A03 Requirement Extraction · W4-A04 Rules and Device Eligibility ·
W4-A05 Candidate Resolution and Explanation · W4-A06 Conformance and Regression

## Context

ADR-0006 (`core/src/compat/compatibility.{h,cpp}`) froze the resolver vocabulary; ADR-0007
(`core/src/adapter/executorch/executorch_capabilities.{h,cpp}`) supplies the one candidate report M0
ships. What remains in W4 is the decision itself: turn verified model metadata into requirements,
compare each candidate against them, and return a ranked eligible list with per-candidate reasons —
without loading or executing anything and without changing the public ABI.

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | **Extraction (A03)** — `ModelDescriptor` holds the verified metadata a caller has: optional manifest `model_identity`, optional `verified_identity`, required `format`, optional `min_runtime_version`, `required_operators` + `operator_inventory_declared`, `required_device_features`, `input_spec`, `output_spec`. `extract_model_requirements()` normalises name lists, refuses contradictions, and validates via A01. Output is `RequirementExtraction{ ok, requirements, error }` | W4 consumes verified metadata; trust/signature validation stays in M2 |
| D2 | Two identities present and different → `model_identity: manifest identity and verified artifact identity differ`. Operators listed without `operator_inventory_declared` → `required_operators: cannot declare operators without an approved operator extraction`. Requirements keep the manifest identity verbatim, else the verified one, else `""` | Never resolve one model version and silently load another; never invent an operator set |
| D3 | `operators_known` is `Supported` with source `"manifest operator list from approved extraction"` only when `operator_inventory_declared` is true; otherwise `Unknown` with source `"no approved operator extraction exists"`. A declared empty list means "truly no operator requirement" | TinyCNN has no public operator set — operators stay unknown until an approved extraction exists |
| D4 | **Rules (A04)** — `evaluate_candidate(requirements, capabilities, device)` returns `CompatibilityResult` with **every** blocking failure (not first-failure), each a `Reason{requirement, observed, blocking=true, message}`. Requirement labels: `format:<f>`, `runtime_version`, `dtype:input`, `dtype:output`, `operators_known`, `operator:<name>`, `device_feature:<name>`. Messages say `... is unsupported by the candidate` or `... cannot be verified` | Explainable decisions; no opaque boolean |
| D5 | Outcome from the blocking reasons: any `Unsupported` → `Incompatible`; else any `Unknown` → `Unknown` (fail-closed, ineligible); none → `Compatible`. When both exist the result is `Incompatible` and the `Unknown` reasons stay in the list | Same tri-state merge rule as ADR-0006 |
| D6 | Version predicate compares `min_runtime_version` with `runtime_version` using A01's strict parse + `compare_runtime_version`; older candidate → `Unsupported` reason; unparseable requirement or report version → `Unknown` reason (fail-closed, no throw) | No implicit upgrade assumption; malformed evidence cannot pass |
| D7 | Device feature evidence is `merge_evidence(profile fact, runtime report fact)`; both sources appear in the merged `Evidence::source` (`"profile: …; runtime: …"`). A profile that does not mention a feature is `Unknown` for that side. **Both sides must be `Supported` for a positive**: a fact proven by only the profile or only the runtime report stays `Unknown` (fail-closed); `Unsupported` from either side is `Unsupported` | Device facts are caller-supplied (ADR-0006 D8); the merged rule keeps unknown from becoming support |
| D8 | No runtime shape-constraint evidence field exists in M0: tensor shape validity is checked on the requirement side (A01/A03). A04 emits no shape reasons | Do not invent a capability matrix field that no adapter reports |
| D9 | **Resolution (A05)** — `resolve_candidates(requirements, candidates, device)` validates requirements, device profile and every candidate record first; an invalid record returns `ok=false` with `error = "<field>: …"` (candidate errors prefixed `candidate[<i>]: `). Eligible = candidates whose outcome is `Compatible` only. `Unknown` is rejected with its reasons. Ranking: `priority` descending, then `runtime_id`, `runtime_version`, `report_version` ascending | Deterministic, side-effect-free, registry-order independent; never "first registered wins" |
| D10 | `ResolutionResult{ ok, error, eligible, rejected }`; "no compatible candidate" is `ok=true, eligible.empty()` with `rejected` diagnostics. `describe(ResolutionResult)` prints eligible/rejected lines and every reason; `describe` is deterministic and also prints `resolution failed: <error>` when `!ok` | No silent choice; diagnostics name requirement + candidate fact |
| D11 | **Conformance (A06)** — table-driven matrix over format, version, operators, dtypes, device features, unknown facts, ranking and no-match; candidate-order permutation (all 24 orders for 4 candidates) and repeat runs produce identical ordering; TinyCNN metadata compatibility checked against the real A02 report without executing the model; a real-adapter integration target feeds `ExecuTorchAdapter::input_spec()/output_spec()` through extraction → resolution; the capability snapshot `report_version` is printed in test output | Compatibility is not execution correctness — W3 parity stays the runtime correctness gate |
| D12 | No change to `core/include/edgeflow/`, `ExecutionInterface`, `Engine`, `Predictor`, `ef_*` exports, or `ef_status_t`. All new types live in `core/src/compat/` | The public ABI is frozen (ADR-0004) |

## Rule table (A04)

| Requirement | Candidate fact | Outcome | Reason requirement |
|---|---|---|---|
| `format` `pte` | `lookup_format` Supported / Unsupported / Unknown | ok / Incompatible / Unknown | `format:pte` |
| `min_runtime_version` A.B.C | candidate version ≥ / < / unparseable | ok / Incompatible / Unknown | `runtime_version` |
| input or output dtype | `lookup_dtype` Supported / Unsupported / Unknown | ok / Incompatible / Unknown | `dtype:input` / `dtype:output` |
| `operators_known` Unsupported | manifest evidence | Incompatible | `operators_known` |
| each `required_operators` name | `lookup_operator` Supported / Unsupported / Unknown | ok / Incompatible / Unknown | `operator:<name>` |
| each `required_device_features` name | `merge(profile, runtime report)` Supported / Unsupported / Unknown | ok / Incompatible / Unknown | `device_feature:<name>` |
| no operator requirement (`{}`) | n/a | no reason | — |

## Proposed names and files (internal; none in a public header)

| Path | Symbols | Role |
|---|---|---|
| `core/src/compat/requirements.h/.cpp` | `ModelDescriptor`, `RequirementExtraction`, `extract_model_requirements` | A03 extraction |
| `core/src/compat/rules.h/.cpp` | `evaluate_candidate` | A04 predicates |
| `core/src/compat/resolver.h/.cpp` | `CandidateDecision`, `ResolutionResult`, `resolve_candidates`, `describe(ResolutionResult)` | A05 resolution |
| `tests/unit/test_requirements.cpp` | `EdgeFlowModelRequirementsTest` | A03 tests |
| `tests/unit/test_compat_rules.cpp` | `EdgeFlowCompatibilityRulesTest` | A04 tests |
| `tests/unit/test_compat_resolver.cpp` | `EdgeFlowCandidateResolutionTest` | A05 tests |
| `tests/unit/test_compatibility_matrix.cpp` | `EdgeFlowCompatibilityMatrixTest` | A06 matrix + TinyCNN metadata vs real A02 report |
| `tests/unit/test_executorch_compat_integration.cpp` | `EdgeFlowExecuTorchCompatibilityIntegrationTest` | A06 real-adapter metadata → requirements → resolution |

## Scope and non-goals

**In:** the files above, their unit/integration tests, CMake registration.

**Out:** loading/warming/executing models (W3), memory budgets (W5), device probing, manifest parsing
from disk (M1), signatures/hashes (M2), any public C API.

## Done when

`ctest --test-dir build` 35/35 (31 EdgeFlow), `ctest -R EdgeFlow` 31/31 in build/release/sanitize/tsan,
`libedgeflow.dylib` 21 `ef_*` exports and 0 ExecuTorch symbols, `core/include/edgeflow/` untouched,
`core/src/compat/` still free of `<executorch/…>` includes, capability snapshot printed by the matrix
test.
