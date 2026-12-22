# M8 — Contracts + Predictor (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0025; physical
Android/iOS contract/predictor lanes **Unverified** — host arm64 only, tinycnn).
**Branch:** merged to `main` (formerly `m8-contracts-predictor`).

M8 adds a shared versioned typed contract engine, four-layer validation with
privacy-safe stable errors, an allowlisted conversion/operation registry with
declared copy/resource accounting, and a named predictor registry with exact
dependency resolution and M0 factory handoff through M1/M2/M3/M4/M5 owners.

| Assignment | Page | Result |
|---|---|---|
| A01 Typed Contract Schema and Versioning | [A01](A01-contract-schema-versioning.md) | Explicit immutable schema v1, canonical round-trip/digest, M1 mapping |
| A02 Four-Layer Validation and Compatibility Errors | [A02](A02-four-layer-validation-errors.md) | Structure → static types → runtime compat → instance values/outputs; no raw values |
| A03 Value/Tensor Conversion and Operation Registry | [A03](A03-conversion-operation-registry.md) | Allowlisted NHWC U8 → NCHW F32 normalize, copies=1/alloc=1, chain output revalidation |
| A04 Named Predictor Registry and Dependency Resolution | [A04](A04-predictor-registry-resolution.md) | Immutable specs/providers, exact pins, resolution report/digest, no fallback |
| A05 Contract Round-Trip and Predictor Conformance | [A05](A05-roundtrip-predictor-conformance.md) | Unit + C11 real TinyCNN resolution/factory/parity, gate/evidence |

Additive public ABI: `core/include/edgeflow/ef_contract.h` (20 exports;
inventory 121). `ctest` 63/63. Evidence `docs/evidence/m8/`; report/matrix
`docs/m8/`. Device/Release/sanitizer, real providers, M14 facade/npm SDK,
arbitrary ops and domain media/tokenizer frameworks remain Unverified/out of scope.
