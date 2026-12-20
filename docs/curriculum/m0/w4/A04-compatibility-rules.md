# W4 A04 — Compatibility Rules and Device Eligibility

**State:** `done`

Evaluate one candidate against a requirement record and device facts; report every blocking failure
with a reason.

## Rules (`evaluate_candidate`, ADR-0008 D4–D8)

| Requirement | Candidate fact | Reason label |
|---|---|---|
| `format` | `lookup_format` | `format:<f>` |
| `min_runtime_version` | strict parse + compare; older → `Unsupported`; unparseable → `Unknown` | `runtime_version` |
| input / output dtype | `lookup_dtype` | `dtype:input` / `dtype:output` |
| `operators_known` Unsupported | manifest evidence | `operators_known` |
| each required operator | `lookup_operator` | `operator:<name>` |
| each required device feature | `merge_evidence(profile fact, runtime report fact)`; both sides must be `Supported` | `device_feature:<name>` |

Messages: `required … is unsupported by the candidate` or `required … cannot be verified: report does
not cover it`. Merged device evidence source is `"profile: …; runtime: …"`.

Outcome: any `Unsupported` → `Incompatible`; else any `Unknown` → `Unknown`; else `Compatible`.
All blocking reasons are returned — never first-failure-only. Shape validity stays on the requirement
side (no runtime shape-constraint field exists in M0, D8). Device eligibility is not resource admission
(W5).

## Acceptance criteria

- [x] Each predicate covered independently: supported / unsupported / unknown
- [x] Version below, equal, above; unparseable candidate and malformed requirement fail closed
- [x] Profile-only or runtime-only feature support stays `Unknown`
- [x] Multiple simultaneous failures all reported; `Unsupported` dominates the outcome
- [x] `operators_known` Unsupported produces a blocking reason

## Evidence

`EdgeFlowCompatibilityRulesTest`:
`Compatibility rules test passed: format, version, dtype, operators, device features, merged device evidence, multi-failure reporting`

**Next:** A05 — Candidate Resolution and Explanation
