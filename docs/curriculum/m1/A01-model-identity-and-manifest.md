# M1-A01 — Model Identity and Manifest

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest` (manifest group), `EdgeFlowModelAbiTest`

## Implemented
- Identity key `(model_id, version >= 1, variant)`; variant dimensions (`precision`, optional
  `backend`, `quality`) are explicit manifest fields.
- `ef_model_manifest_t` (struct_version 1, schema_version 1): model, version, variant, variant
  dimensions, license (required), optional SBOM ref, 1..4 artifact entries (relative path, size,
  lowercase SHA-256), input/output tensor contracts, runtime constraints (format, min ABI, min
  runtime semver, runtime id, required precision/backend, required ops, capability bits).
- Canonical serialization `edgeflow.model.manifest.v1` (fixed key order, `-` for empty optionals,
  artifacts sorted by path, ops sorted + deduped) → SHA-256 via `ef_model_manifest_digest`.
- Registration semantics: new key → `REGISTERED`; same key + same digest → idempotent; same key +
  different digest → `EF_CONFLICT`; registration never means installed/validated/ready.
- Validation rejects missing identity, version < 1, invalid charset/path traversal, duplicate
  artifact paths, malformed digests, size/dimension bounds/overflow, unknown capability bits and
  unknown critical flags; unsupported struct/schema versions → `EF_NOT_SUPPORTED`.

## Evidence / acceptance
- Canonical digest stable across artifact-order/op-order permutations (`test_model_lifecycle.cpp`).
- Manifest round-trip; tampered/unknown-field canonical bytes rejected by the strict parser.
- `EdgeFlowModelAbiTest` checks digest buffer sizing, visibility of `REGISTERED != INSTALLED`,
  idempotent re-register and conflict. See `docs/evidence/m1/model-lifecycle.log`.
