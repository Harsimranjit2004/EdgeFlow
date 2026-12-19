# A11 — ABI Versioning

**State:** `done`

The ABI is stable across releases or the product has no promise at all. Versioning is a rule set, not a
number: additive struct growth, append-only enums, and a major bump for anything else.

## Deliverables (as shipped)

| Piece | Path | What it does |
|---|---|---|
| Version pair | `core/include/edgeflow/ef_core.h`, `core/src/api/c_api.cpp` | `EF_ABI_VERSION` (compile time) and `ef_abi_version()` (runtime) |
| Policy | `docs/decisions/ADR-0004-abi-versioning-policy.md` | compatible vs breaking, deprecation, migration procedure |
| Frozen header set | `tests/conformance/frozen_v1/edgeflow/` | byte-for-byte copy of the v1 public headers |
| Frozen gate | `tests/conformance/test_abi_frozen_v1.c` | compiles against the frozen set, links the live library |
| Drift gate | `tests/conformance/test_abi_layout_v1.c` | compiles against the live headers, asserts the same literals |

## Acceptance criteria

- [x] `ef_abi_version()` returns `EF_ABI_VERSION` and a conformance test asserts it
- [x] A test compiles against a frozen copy of the v1 headers and still links the current library
- [x] Reordering or removing a public struct field fails a static assert
- [x] Enum values are append-only and asserted numerically (status 0–11, run states 0–4)
- [x] The policy is written where a contributor will find it, with a migration procedure

## The gate is two-directional

`test_abi_frozen_v1.c` proves the **library** still satisfies v1: symbols link, layouts match literals,
`ef_abi_version()` is 1. `test_abi_layout_v1.c` proves the **headers** have not drifted from the same
literals. Change a header and the second fails before a caller compiles; break a symbol and the first
fails to link. Both are C11 and both are in the default `-R EdgeFlow` run, so neither can rot silently.

## Verification

```bash
cmake --build build && ctest --test-dir build -R "EdgeFlowAbi" --output-on-failure
```

Closed on 2026-12-14: `EdgeFlowAbiLayoutTest` and `EdgeFlowAbiFrozenTest` pass in all four lanes (21/21).

## References

- `docs/decisions/ADR-0004-abi-versioning-policy.md`
- `docs/reference/architecture/api-design.md` §7
- `docs/reference/architecture/package-architecture.md` §4

**Next:** A12 — Conformance Testing
