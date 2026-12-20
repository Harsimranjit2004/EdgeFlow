# W4 A03 — Model Requirement Extraction

**State:** `done`

Turn verified model metadata into a validated requirement record, refusing contradictions before any
candidate is looked at.

## Extraction (`extract_model_requirements`, ADR-0008 D1–D3)

Input `ModelDescriptor`: optional manifest `model_identity`, optional `verified_identity`, required
`format`, optional `min_runtime_version`, `required_operators` + `operator_inventory_declared`,
`required_device_features`, `input_spec`, `output_spec` (both copied from W3 method metadata).

| Step | Rule |
|---|---|
| identity | two non-empty and different → `model_identity: manifest identity and verified artifact identity differ`; result keeps manifest identity, else verified, else `""` |
| operators | list non-empty without declared inventory → `required_operators: cannot declare operators without an approved operator extraction` |
| `operators_known` | `Supported` (`"manifest operator list from approved extraction"`) when declared — including the declared-empty case; else `Unknown` (`"no approved operator extraction exists"`) |
| lists | `normalize_names` (sort + unique) on operators and device features |
| validation | `validate_model_requirements` — field-named error on failure |
| output | `RequirementExtraction{ ok, requirements, error }`; no exceptions |

## Acceptance criteria

- [x] Valid descriptor yields a record that validates; specs are copied by value
- [x] Identity mismatch and undeclared operator list refused with field-specific messages
- [x] Empty entries, bad format, malformed version, bad specs rejected
- [x] TinyCNN descriptor extracts with `operators_known = Unknown` (no invented operator set)
- [x] Mutating the descriptor after extraction does not change the requirements

## Evidence

`EdgeFlowModelRequirementsTest`:
`Model requirement extraction test passed: identity, operator inventory, normalisation, fail-closed validation, copy semantics`
and the A06 integration test compares extracted specs with `ExecuTorchAdapter::input_spec()/output_spec()`.

**Next:** A04 — Compatibility Rules and Device Eligibility
