# W4 A01 — Compatibility Inputs and Data Model

**State:** `done`

Freeze the facts the resolver compares and make "unknown" a first-class state before any rule exists.

## Decisions (ADR-0006, D1–D10)

- Internal C++17 value types in `core/src/compat/`; no public header, no exported symbol, no new
  `ef_status_t`.
- Every capability fact is `Evidence { state, source }` defaulting to `Unknown` / `"not reported"`.
- **Unknown is not support** — `merge_evidence`: `Unsupported` dominates, then `Unknown`, else `Supported`.
- Records are copied by value; tensor contracts are `TensorSpec` copies; descriptor `data` is never held.
- `ModelRequirements` (format, optional min version, operators + `operators_known`, device features,
  input/output specs, optional identity), `RuntimeCapabilities` (id, version, report_version, source,
  evidence maps for dtypes/formats/operators/device_features, `priority`), `DeviceProfile` (caller facts),
  `Reason{requirement, observed, blocking, message}`, `CompatibilityResult{outcome, reasons}`.
- Missing map key resolves to `Unknown` through lookup helpers with a source naming the report.
- Validation returns `""` or `"<field>: <reason>"`; no exceptions, no new statuses.

## Acceptance criteria

- [x] Field inventory with source, validity rule and UNKNOWN representation (ADR-0006)
- [x] Strict `MAJOR.MINOR.PATCH` parse/compare; leading zeros rejected
- [x] Validators for all three records; unknown dtype keys rejected; evidence source rule enforced
- [x] Worked samples as data (compatible / operator unknown / operator unsupported)
- [x] `EdgeFlowCompatibilityResolverTest` covers positive and negative for every rule

## Evidence

`EdgeFlowCompatibilityResolverTest`:
`Compatibility data model test passed: tri-state evidence, version rules, lookups, validation, describe, worked samples`
— `ctest` 29/29 at close (now 35/35 with A02–A06).

**Next:** A02 — Runtime Capability Reporting
