# ADR-0006 — Compatibility resolver contract (W4-A01)

**Status:** accepted · **Date:** 2026-12-19 · **Scope:** M0 / W4 — Compatibility Resolver
**Assignment:** W4-A01 — Compatibility Inputs and Data Model

## Context

M0 ends with a real ExecuTorch adapter behind `ExecutionInterface` (`models/tinycnn.pte` runs and
matches the reference). Nothing in the repository yet decides **whether a model can be attempted on a
runtime before loading it**. The research manuals sketch a resolver that compares model/manifest
requirements with runtime `Capabilities` and device information and returns ranked compatible
candidates with reasons — `Resolver::resolve(manifest, device)` — but that sketch is illustrative and
was never compiled. There is no capability report, no device profile, no compatibility value types and
no operator support inventory.

The only capability-adjacent code today is `is_runtime_supported_dtype()` in `core/src/tensor/dtype.cpp`
(`true` only for `EF_DTYPE_FLOAT32`) and the metadata-derived `TensorSpec` that the adapter produces.
Neither is a compatibility decision.

W4 is the workshop that supplies that decision. This ADR freezes its vocabulary **before** any rule is
written. It changes no public header, adds no exported symbol, and adds no `ef_status_t` value.

## Decisions

| # | Decision | Rationale |
|---|---|---|
| D1 | Resolver types live in `core/src/compat/` and are internal C++17, runtime-neutral value types. `core/include/edgeflow/` and the 21 exported `ef_*` symbols are unchanged | The public headers are the product; a capability query in C would be an ABI change (W2 A11) and is not approved |
| D2 | Every capability fact is `Evidence { EvidenceState state; std::string source; }`. Default-constructed evidence is `Unknown` with source `"not reported"` — never `Supported` | A fact exists only when someone reports it and says where it came from |
| D3 | **Unknown is not support.** Merge rule (one function, `merge_evidence`): `Unsupported` dominates, then `Unknown`, else `Supported`. `Unknown` is never coerced to either direction. A mandatory requirement whose candidate fact is `Unknown` is treated as **cannot verify → ineligible (fail-closed)** | A missing fact must not become a permissive match; "not verified" and "incompatible" stay distinct all the way into the reason list |
| D4 | Records are plain values, copied by value, immutable for one resolution attempt. No pointers into caller memory are retained. Tensor contracts use the existing `edgeflow::TensorSpec` copied through W2 metadata validation — `ef_tensor_desc_t::data` is never stored or dereferenced | Reuse ADR-0001's copied-metadata rule; results must be reproducible from the record alone |
| D5 | `ModelRequirements` = format + optional `min_runtime_version` + `required_operators` paired with `operators_known` evidence + `required_device_features` + `input_spec` / `output_spec` + optional `model_identity` (preserved verbatim when present) | Only facts a manifest or W3 metadata can actually state; no TinyCNN-specific fields |
| D6 | `RuntimeCapabilities` = `runtime_id`, `runtime_version`, `report_version`, `source` (all required, non-empty) + evidence maps for dtypes, formats, operators and device features + static integer `priority` (ranking input for A05; not a latency/cost/energy score) | Provenance and versioning are what make a decision reviewable after a runtime upgrade |
| D7 | A missing key in any evidence map resolves to `Unknown` through lookup helpers (`lookup_dtype`, `lookup_format`, `lookup_operator`, `lookup_device_feature`). Absence is neither support nor a declared lack of support | "the report does not cover X" is the truth; inventing either answer is not |
| D8 | `DeviceProfile` facts are supplied by the caller/profile (`device_id`, `source`, `features` map). W4 never probes hardware and never fabricates a device fact; a missing feature is `Unknown` | Device discovery belongs to the mobile/device workshops; W4 consumes what it is given |
| D9 | Validation is explicit: `validate_model_requirements`, `validate_runtime_capabilities`, `validate_device_profile` return `""` when valid, otherwise `"<field>: <reason>"`. No exceptions and no new `ef_status_t` values. A03/A05 wrap those messages into the existing status vocabulary | Errors point at the failing field without leaking file contents, and the status set stays frozen |
| D10 | `CompatibilityResult` = `outcome` (`Compatible` / `Incompatible` / `Unknown`) + a `reasons` list where each `Reason` names the requirement, carries the observed `Evidence`, and is marked `blocking`. No opaque boolean anywhere | The guide requires explainable outcomes; a failed decision must say which requirement and which fact produced it |

## Tri-state semantics

| `merge_evidence` | `Supported` | `Unknown` | `Unsupported` |
|---|---|---|---|
| **`Supported`** | `Supported` | `Unknown` | `Unsupported` |
| **`Unknown`** | `Unknown` | `Unknown` | `Unsupported` |
| **`Unsupported`** | `Unsupported` | `Unsupported` | `Unsupported` |

Outcome mapping (computed from the blocking reasons in A04, defined here so every later assignment uses
the same words):

| Blocking reasons present | `outcome` | Meaning for a caller |
|---|---|---|
| none | `Compatible` | Metadata says the runtime **can be attempted** — not that the model loads, runs correctly, or fits in memory |
| at least one `Unsupported`, no `Unknown` | `Incompatible` | The candidate is definitely refused, with per-requirement reasons |
| at least one `Unknown` (and no `Unsupported`) | `Unknown` | The decision cannot be verified; treated as ineligible (fail-closed) |
| both `Unsupported` and `Unknown` | `Incompatible` | `Unsupported` dominates the merge; the `Unknown` reasons stay in the list for diagnosis |

## Field inventory

### `ModelRequirements`

| Field | Type | Source | Unit | Validity rule | UNKNOWN representation |
|---|---|---|---|---|---|
| `model_identity` | `std::string` | manifest / caller | text | optional; non-empty when supplied, preserved verbatim (never normalised) | `""` = not supplied |
| `format` | `std::string` | manifest or W3 metadata | name | required, non-empty, lowercase ASCII `[a-z0-9]` | never unknown — missing is invalid |
| `min_runtime_version` | `std::string` | manifest | `MAJOR.MINOR.PATCH` | optional; when non-empty strict 3-part numeric version: digits only, no sign, no leading zeros except `"0"`, each part fits `uint32_t` | `""` = no version constraint declared |
| `required_operators` | `std::vector<std::string>` | approved extraction (none exists today) | names | each non-empty; normalised to sorted unique before validation | paired with `operators_known` |
| `operators_known` | `Evidence` | provenance of the operator extraction | — | `source` non-empty | default `Unknown` → operator requirements cannot be verified |
| `required_device_features` | `std::vector<std::string>` | manifest | names | each non-empty; sorted unique | `{}` = none required (not unknown) |
| `input_spec`, `output_spec` | `edgeflow::TensorSpec` | W3 method metadata / manifest | elements, bytes | `is_known_dtype(dtype)`; `rank` in `1..EF_MAX_TENSOR_RANK`; every dim > 0; `element_count` > 0; `byte_count == element_count * dtype_size(dtype)`; no arithmetic overflow | never unknown — invalid if broken |

A requirement dtype being *known* (`EF_DTYPE_FLOAT16` is a known dtype value) is a validity fact, not a
support claim. Whether a runtime supports it is decided on the capability side, not here.

### `RuntimeCapabilities`

| Field | Type | Source | Unit | Validity rule | UNKNOWN representation |
|---|---|---|---|---|---|
| `runtime_id` | `std::string` | adapter identity (e.g. `"executorch"`) | text | required, non-empty | required — invalid if empty |
| `runtime_version` | `std::string` | runtime build (e.g. ET commit `985c1cec…`) | `MAJOR.MINOR.PATCH` | required, strict 3-part numeric version | required |
| `report_version` | `std::string` | adapter; bumped whenever reported evidence changes | text | required, non-empty | required |
| `source` | `std::string` | provenance (e.g. `"ExecuTorchAdapter evidence — Debug archive …985c1cec"`) | text | required, non-empty | required |
| `dtypes` | `std::map<ef_dtype_t, Evidence>` | adapter tests / dtype policy | dtype key | key must satisfy `is_known_dtype`; value `source` non-empty | missing key → lookup `Unknown` |
| `formats` | `std::map<std::string, Evidence>` | adapter allowlist (`"pte"`) | format name | key non-empty; value `source` non-empty | missing key → lookup `Unknown` |
| `operators` | `std::map<std::string, Evidence>` | adapter operator inventory (**none exists today** → empty map) | operator name | key non-empty; value `source` non-empty | missing key → lookup `Unknown` |
| `device_features` | `std::map<std::string, Evidence>` | adapter/backend report (e.g. `"cpu"`) | feature name | key non-empty; value `source` non-empty | missing key → lookup `Unknown` |
| `priority` | `int` | declared preference | ordinal | any `int`; higher wins; **not** a measured score | n/a |

### `DeviceProfile`

| Field | Type | Source | Unit | Validity rule | UNKNOWN representation |
|---|---|---|---|---|---|
| `device_id` | `std::string` | caller / profile | text | required, non-empty | required |
| `source` | `std::string` | provenance | text | required, non-empty | required |
| `features` | `std::map<std::string, Evidence>` | caller / profile | feature name | key non-empty; value `source` non-empty | missing key → lookup `Unknown` |

### `Reason` and `CompatibilityResult`

| Type | Fields | Rule |
|---|---|---|
| `EvidenceState` | `enum class { Supported, Unsupported, Unknown }` | default `Unknown` |
| `Evidence` | `EvidenceState state = Unknown; std::string source = "not reported";` | `source` non-empty when state ≠ `Unknown` |
| `Reason` | `std::string requirement; Evidence observed; bool blocking; std::string message;` | `message` names the requirement, the observed state and the source |
| `CompatibilityOutcome` | `enum class { Compatible, Incompatible, Unknown }` | — |
| `CompatibilityResult` | `CompatibilityOutcome outcome; std::vector<Reason> reasons;` | `reasons` holds **all** blocking failures (not first-failure only) once A04 fills it |

## Comparison inputs and error behaviour

* Invalid input (broken record) is a **malformed input error**, not a runtime incompatibility.
  `validate_*` returns `"<field>: <reason>"`; A03/A05 turn that into `EF_INVALID_ARGUMENT` through
  `error::StatusError` and `error::boundary`. No new status code is added.
* Missing candidate facts (no report for an operator/dtype/format/feature) are `Unknown` evidence; they
  produce blocking `Unknown` reasons (D3), never `EF_NOT_FOUND`.
* A runtime that cannot describe a capability at all (absent adapter) contributes **no candidate** — not a
  crash and not an all-capable default. Callers must not manufacture capabilities from an absent report.
* The resolver owns no model artifact and no runtime session. Resolving never loads, warms or executes a
  model; loading belongs to W3, session lifecycle to M4, resource admission to W5.

## Worked examples (data only — rules land in A04)

**Compatible data.** Model: format `pte`, input F32 `[1,3,32,32]` (3072 el / 12288 B), output F32
`[1,10]` (10 el / 40 B), no operator requirement (`required_operators = {}`,
`operators_known = Unknown` — nothing claimed). Candidate: `runtime_id = "executorch"`,
`runtime_version` from the pinned build, `dtypes[EF_DTYPE_FLOAT32] = Supported` with source
`"EdgeFlowExecuTorchAdapterTest parity run"`, `formats["pte"] = Supported`, `operators = {}`. Every
mandatory requirement is covered; absence of an operator requirement is not a failure.

**Unknown data.** Same model but requiring operator `X`. Candidate reports `.pte` and Float32
`Supported`, `operators` map has no `X`. `lookup_operator(caps, "X")` returns
`Evidence{Unknown, "<runtime_id> report <report_version> does not cover operator X>"}`. The result must
**not** claim `Compatible`; the reason says the operator requirement cannot be verified.

**Incompatible data.** Candidate explicitly records `operators["X"] = Unsupported`. Lookup returns
`Unsupported`; the candidate is rejected with that reason naming operator `X`, the state and the source.

**Device data.** `DeviceProfile{ "host-macos-arm64", source = "...", features = {} }`: a model requiring
device feature `Y` gets `Unknown` via lookup, not `Supported` and not `Unsupported`. The fact stays
unverified on this host rather than invented.

## Non-goals

| Out of scope | Owner |
|---|---|
| Loading, warming or executing a model; numerical correctness | W3 (`EdgeFlowExecuTorchAdapterTest`, `EdgeFlowPredictorExecutorchAbiTest`) |
| Available memory, arena sizing, budgets, reservations | W5 — Resource Admission Policy |
| Hardware probing, thermal/energy facts, platform discovery | later device integration workshops |
| Ranking heuristics using latency, cost or energy | later policy work (A05 ranks only by declared `priority`, then stable identity) |
| Manifest parsing, signatures, hashes, installation | M1/M2 (trust and integrity); A03 consumes verified metadata only |
| A public C capability query | not in W4; would require ABI review and a versioned additive change (W2 A11) |

## Proposed names and files (all internal; none in a public header)

| Path | Symbols | Role |
|---|---|---|
| `core/src/compat/compatibility.h` | `EvidenceState`, `Evidence`, `ModelRequirements`, `RuntimeCapabilities`, `DeviceProfile`, `Reason`, `CompatibilityOutcome`, `CompatibilityResult` | the value types above |
| `core/src/compat/compatibility.h/.cpp` | `merge_evidence`, `make_evidence`, `evidence_state_name`, `compatibility_outcome_name`, `RuntimeVersion`, `parse_runtime_version`, `compare_runtime_version`, `normalize_names`, `lookup_dtype`, `lookup_format`, `lookup_operator`, `lookup_device_feature`, `validate_model_requirements`, `validate_runtime_capabilities`, `validate_device_profile`, `describe` | tri-state rule, version parsing, lookups, validation, deterministic text |
| `tests/unit/test_compatibility.cpp` | `EdgeFlowCompatibilityResolverTest` | synthetic-record tests: unknown stays unknown, every field's validity, worked samples |

## Scope of W4-A01

**In:** this contract, the value types, validation, version parse/compare, the evidence lookups and the
tri-state merge, plus synthetic tests (positive and negative for every rule). **No** comparison rules
(A04), **no** resolver loop or ranking (A05), **no** adapter capability report (A02), **no** manifest
extraction (A03), and no wiring into `Engine`, `Predictor` or the C ABI.

**Done when:** `EdgeFlowCompatibilityResolverTest` is green in `build` and the three sanitizer/tooling
lanes, `ctest` reports 29/29, `libedgeflow.dylib` still exports the same 21 `ef_*` symbols,
`core/include/edgeflow/` is untouched, and `core/src/compat/` contains no ExecuTorch include.

## Unresolved policy questions (decide before A04/A05)

1. **Ranking priority scale.** Working assumption: plain `int`, higher wins, tie broken by
   `runtime_id` then `runtime_version` (stable identity). Needs confirmation when A05 lands.
2. **Non-blocking reasons.** Working assumption: none exist in M0; every reason A04 emits is blocking.
   If advisory reasons are later desired, the `blocking` flag already carries them and `outcome` ignores
   them.
3. **Wording of `Unknown` vs `Incompatible` at the C ABI boundary.** No public query exists in W4; when a
   future revision exposes one, it must map these outcomes onto existing `ef_status_t` values
   (`EF_NOT_SUPPORTED` for `Incompatible`, `EF_NOT_FOUND` for no candidate at all) without adding codes.
