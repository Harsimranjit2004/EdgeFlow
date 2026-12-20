# W4 — Compatibility Resolver

**State:** `done` · **Milestone:** M0 · **Assignments:** A01–A06

W3 put a real ExecuTorch runtime behind `ExecutionInterface`. W4 answers the question before loading:
**can a candidate runtime be attempted for this model on this device?** It compares model requirements
against runtime capability evidence and device facts and returns ranked eligible candidates with
per-candidate reasons. It never loads, warms or executes a model, and it keeps the public C ABI frozen.

> Provenance: the six assignments are this repository's proposed sequencing of the workshop; W4 is not
> an upstream canonical catalogue. Contracts: ADR-0006 (A01 data model), ADR-0007 (A02 capability
> report), ADR-0008 (A03–A06 rules, resolution, conformance).

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Compatibility Inputs and Data Model](A01-compatibility-data-model.md) | Tri-state `Evidence`, `ModelRequirements`, `RuntimeCapabilities`, `DeviceProfile`, `Reason`, `CompatibilityResult` | `done` |
| A02 | [Runtime Capability Reporting](A02-runtime-capability-reporting.md) | ExecuTorch report from build identity + policy + tests; operators stay `Unknown` | `done` |
| A03 | [Model Requirement Extraction](A03-model-requirement-extraction.md) | `ModelDescriptor` → validated `ModelRequirements`, contradictions refused | `done` |
| A04 | [Compatibility Rules and Device Eligibility](A04-compatibility-rules.md) | Per-field predicates, merged device evidence, all-failures reporting | `done` |
| A05 | [Candidate Resolution and Explanation](A05-candidate-resolution.md) | Deterministic ranking, fail-closed unknown, no silent choice | `done` |
| A06 | [Resolver Conformance and Regression](A06-conformance-and-regression.md) | 16-row matrix, 24-permutation stability, TinyCNN metadata + real adapter integration | `done` |

## Files

| Path | Role |
|---|---|
| `core/src/compat/compatibility.h/.cpp` | A01 vocabulary: `EvidenceState`, `Evidence`, records, merge rule, strict version parse, lookups, validation, `describe` |
| `core/src/adapter/executorch/executorch_capabilities.h/.cpp` | A02 report (ET-free): `executorch_runtime_capabilities()`, `make_executorch_capabilities(version, commit)` |
| `core/src/compat/requirements.h/.cpp` | A03 extraction: `ModelDescriptor`, `extract_model_requirements` |
| `core/src/compat/rules.h/.cpp` | A04 predicates: `evaluate_candidate` |
| `core/src/compat/resolver.h/.cpp` | A05 resolution: `resolve_candidates`, `describe(ResolutionResult)` |
| `tests/unit/test_compatibility.cpp` | `EdgeFlowCompatibilityResolverTest` (A01) |
| `tests/unit/test_executorch_capabilities.cpp` | `EdgeFlowExecuTorchCapabilitiesTest` (A02; no ET include dirs) |
| `tests/unit/test_requirements.cpp` | `EdgeFlowModelRequirementsTest` (A03) |
| `tests/unit/test_compat_rules.cpp` | `EdgeFlowCompatibilityRulesTest` (A04) |
| `tests/unit/test_compat_resolver.cpp` | `EdgeFlowCandidateResolutionTest` (A05) |
| `tests/unit/test_compatibility_matrix.cpp` | `EdgeFlowCompatibilityMatrixTest` (A06; prints capability snapshot) |
| `tests/unit/test_executorch_compat_integration.cpp` | `EdgeFlowExecuTorchCompatibilityIntegrationTest` (A06; real W3 metadata → resolution) |
| `docs/decisions/ADR-0006…0008` | the frozen contracts |

## Evidence

- `ctest --test-dir build` → **35 / 35** (4 native + 31 EdgeFlow)
- `ctest -R EdgeFlow` → **31 / 31** in `build`, `build-release`, `build-sanitize`, `build-tsan`
- `scripts/run_conformance.sh` → **10 / 10** per lane — "Conformance: all lanes green" (unchanged; W4 adds
  no C ABI surface)
- Matrix output: `capability snapshot: 1.5.0+985c1cec` then
  `Compatibility matrix test passed: 16 rows, permutation stability (24 orders), no-match diagnostics, TinyCNN vs real report`
- Integration output: `ExecuTorch compatibility integration passed: real model metadata resolves to executorch (report 1.5.0+985c1cec)`
- `libedgeflow.dylib`: **21** `_ef_*` exports, **0** ExecuTorch symbols; `core/include/edgeflow/` unchanged

## Exit criteria

- [x] Every comparison input has a source, validity rule and an explicit UNKNOWN representation
- [x] `Unknown` never becomes support; missing operator/device evidence fails closed
- [x] Outcomes carry actionable, candidate-specific reasons (all blocking failures, not first-only)
- [x] Resolution is deterministic under candidate-order permutation and repeated runs
- [x] Real runtime claims are backed by tests (A02 report vs policy/drift guard; A06 integration)
- [x] W3 load/run/parity and W5 resource admission remain separate responsibilities
- [x] No public header, no exported symbol, no new `ef_status_t` value
