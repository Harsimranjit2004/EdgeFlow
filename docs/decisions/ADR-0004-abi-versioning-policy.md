# ADR-0004 — ABI versioning policy

**Status:** Accepted
**Date:** 2026-12-14
**Assignments:** W2 A11 (ABI Versioning), enforced by A12
**Supersedes:** none

## Context

W2 now exports 21 functions across four handle types, two public structs and three enums. Nothing yet
states what counts as a compatible change, so the first "small" edit — reordering a field, renumbering a
status, tightening a parameter — silently breaks every caller that compiled against an earlier build. A
promise without a test is not a contract, so this ADR pairs the rules with a build gate.

## Decisions

### 1. A single major number, exposed twice

`EF_ABI_VERSION` (compile-time macro in `ef_core.h`) and `ef_abi_version()` (runtime) both report `1`.
A caller compares the two to detect a mismatched deployment. The number covers the whole public surface,
not individual functions: there are no per-struct ABI versions beyond `struct_version` for size
negotiation.

### 2. What is compatible without a bump

- Adding a **new function**.
- Adding a **new trailing field** to a public struct, with its `struct_version` incremented and
  `struct_size` continuing to mean "the size the caller knows".
- Adding a **new enum value at the end** (`ef_status_t`, `ef_dtype_t`, `ef_run_state_t`).
- Adding a new public header.

### 3. What requires `EF_ABI_VERSION` to be incremented

- Removing or renaming any exported symbol.
- Changing a parameter list, return type, or calling convention.
- Reordering, removing, or narrowing a struct field; changing field alignment.
- Renumbering or reusing an enum value. **Enum values are append-only and never reused.**
- Changing ownership or lifetime semantics of an existing call.
- Changing a status returned for an existing, previously documented failure.

### 4. Struct negotiation stays the caller's job

Every public struct begins with `uint32_t struct_size; uint32_t struct_version;`. A function that takes
one must reject `struct_size < sizeof(...)` with `EF_INVALID_ARGUMENT` and an unknown version with
`EF_NOT_SUPPORTED`. A caller built against v1 keeps working against a library that appended fields,
because the library must never read past the caller's `struct_size`.

### 5. Symbols and visibility

Only `extern "C" EF_API` symbols are exported. The library is built with `CXX_VISIBILITY_PRESET hidden`,
so an internal helper cannot leak by accident and an export cannot be added by accident. `nm -gU` on the
shared object is the source of truth, and it is checked by hand in the assignment record.

### 6. Deprecation

A deprecated function stays exported and keeps working for the life of the major version. It gains a
`/* Deprecated: use X. Removed in ABI 2. */` comment in the header. Removal happens only with a major
bump. There is no other deprecation mechanism, because there is no ABI-level attribute that C callers
can act on.

### 7. The gate: two tests, two directions

| Test | Header set | Proves |
|---|---|---|
| `test_abi_frozen_v1.c` | a byte-for-byte copy in `tests/conformance/frozen_v1/` | the library still satisfies the v1 contract: symbols link, layouts match literals, `ef_abi_version()` is 1 |
| `test_abi_layout_v1.c` | the live headers | the live headers have not drifted from the same literals |

The pair makes drift loud in both directions: change a header and the layout test fails before a caller
compiles; break a symbol and the frozen test fails to link.

### 8. Procedure for an intentional breaking change

1. Bump `EF_ABI_VERSION` and `soname`-equivalent build settings.
2. Copy the new headers over `tests/conformance/frozen_v1/`.
3. Update the literal offsets and enum values in both ABI tests in the same commit, so the diff shows a
   reviewer exactly what changed.
4. Record the change and its migration note in a new ADR.

## Consequences

- Adding a field to `ef_engine_config_t` is cheap and safe; reordering one is impossible without a red
  build. That is the intended asymmetry.
- The frozen copy is duplicate code on purpose. Regenerating it automatically would defeat the purpose —
  the update must be a deliberate, reviewed act.
- `EF_RUN_TIMED_OUT` does not exist yet precisely because of decision 3: adding it later is append-only
  and free, whereas shipping a meaningless value now would be a permanent lie.

## Validation record

`EdgeFlowAbiFrozenTest` and `EdgeFlowAbiLayoutTest` pass in Debug, Release, ASan+UBSan and TSan with the
rest of the suite (21/21). The frozen set is `edgeflow.h`, `ef_core.h`, `ef_types.h`, `ef_status.h`,
`ef_export.h`, `ef_engine.h`, `ef_buf.h`, `ef_predictor.h`, `ef_run.h`.
