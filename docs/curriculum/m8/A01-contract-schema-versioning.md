# M8-A01 — Typed Contract Schema and Versioning

**Status:** done (host/core; ADR-0025) · **Tests:** `EdgeFlowContractUnitTest`, `EdgeFlowContractAbiTest`

## Implemented
- Additive `ef_contract.h` (20 exports; inventory 121): versioned contract/tensor/bound-value/error/operation/provider/predictor structs; contract schema v1 separate from model artifact version and predictor spec version.
- Immutable one-sided or bundled contracts up to 4 ports/side: token port names, dtype, rank 1..8, static or bounded dynamic shape min/max (unbounded/missing rejected), explicit layout (`NCHW/NHWC/FLAT`), normalization (`NONE/0..1/-1..1/AFFINE_DECLARED`), semantic (`GENERIC/IMAGE_RGB/IMAGE_GRAYSCALE/EMBEDDING/LOGITS/COORDINATES/BOOLEAN_METADATA/STATISTICS`), optionality (`REQUIRED/OPTIONAL`), dtype-consistent precision bits, bounded numeric bounds (FLOAT32/INT32/UINT8), finite-values flag, bounded namespaced app metadata (≤128 B).
- Missing/unspecified layout/normalization/semantic/optionality rejected; no inference from names/shapes/suffixes; no implicit defaults/normalization.
- Canonical `edgeflow.contract.v1` text serialize/deserialize preserves all fields; `ef_contract_digest` SHA-256 over canonical bytes (metadata included); deserializer strict on unknown critical fields, accepts additive `opt.*` lines ignored in v1; schema v2 -> `EF_NOT_SUPPORTED`; small buffer -> `EF_QUOTA` with required length.
- M1 manifest mapping: manifest provides dtype/rank/static dims only; M8 model contracts explicitly declare layout/normalization/semantic and must match manifest static I/O; manifests not rewritten.

## Evidence / acceptance
- Unit + C11: full round-trip with metadata, digest equality/stability, metadata bound/namespace rejection, schema/version/duplicate/port/layout/semantic/dynamic/bounds matrices, unknown critical vs optional lines, bounded dynamic dims round-trip, manifest static shape mapping without semantic guessing.
