# M2-A02 — Artifact Integrity and Streaming Digests

**Status:** done on host/core + public C ABI (ADR-0019) · **Tests:** `EdgeFlowTrustIntegrityTest`, `EdgeFlowTrustAbiTest`

## Implemented
- Policy: whole-file SHA-256 bound to exact byte size for each manifest artifact; **no chunk
  digests adopted** in this slice.
- `ef_integrity_verify_file(path, expected_size, expected_sha256, result)` streams with a fixed
  64 KiB buffer, reports expected/actual size and SHA-256 and `verified` 0/1; missing file
  `EF_NOT_FOUND`; malformed expected digest `EF_INVALID_ARGUMENT`.
- Staged install (M1) re-verifies while writing, checks exact size + final SHA-256, atomically
  renames immutable content-addressed blobs and never overwrites active bytes; mismatch discards
  staging and preserves active state.
- Resume/retry is bound to one transfer token's artifact identity; completion always re-hashes the
  full file, so bytes from different identities cannot be combined. Multi-artifact manifests return
  `EF_NOT_SUPPORTED` before commit; archive bundles must match the manifest inventory exactly.
- Measured host cost: 16 MiB fixture verified in ~184 ms (`TRUST_METRIC`, evidence JSON).

## Evidence / acceptance
- Single-byte tamper (same size, different digest), truncated (−1 byte), extra byte (+1), known-answer
  SHA-256, 16 MiB streaming fixture with bounded buffer; identity-bound resume rejection then
  successful retry; multi-artifact rejection; archive inventory/digest mismatch with staging cleanup.
- Integrity is never described as publisher authenticity.
