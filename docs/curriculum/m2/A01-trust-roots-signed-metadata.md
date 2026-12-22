# M2-A01 — Trust Roots and Signed Metadata

**Status:** done on host/core + public C ABI (ADR-0019) · **Tests:** `EdgeFlowTrustIntegrityTest`, `EdgeFlowTrustAbiTest`

## Implemented
- Ed25519 verification (RFC 8032) via vendored public-domain TweetNaCl
  (`core/src/trust/third_party/tweetnacl.{c,h}`); only algorithm `"ed25519"` accepted.
- Trust roots: app-pinned `ef_trust_key_t` entries `(publisher_id, key_id, public_key, ACTIVE|REVOKED)`,
  threshold `min_signatures` over **distinct active keys**. `ef_trust_store_update_roots` rotates
  (add new key + revoke old); invalid roots (duplicate key id, zero key, unsupported algorithm,
  bad threshold) rejected. No network root fetch; not a TUF implementation.
- Canonical signed payload `edgeflow.signed.manifest.v1` binds publisher, `metadata_version`,
  `rollback_epoch`, `issued_at`, `expires_at`, `manifest_sha256` and the full M1 canonical manifest
  bytes; `ef_trust_signed_payload` emits signing bytes. Signatures over non-canonical bytes fail.
- Verdict enum: `TRUSTED`, `UNTRUSTED`, `MALFORMED`, `UNKNOWN_KEY`, `REVOKED`, `EXPIRED`,
  `NOT_YET_VALID`, `THRESHOLD_FAILED`, `REPLAY`, `CONFLICT`, `ROLLBACK_REJECTED`, `CLOCK_ROLLBACK`,
  `UNSUPPORTED_ALGORITHM`, `POLICY_REJECTED`; bounded reason + key id + digests. Any unknown.
  revoked or invalid signature fails the envelope closed.
- Parser/installer are not reached before authentication: forged/expired metadata with a missing
  source path still returns `EF_UNTRUSTED`.

## Evidence / acceptance
- RFC 8032 known-answer vectors #1/#2 + negative flips; forged signature, wrong publisher binding,
  unauthorized key, non-canonical payload, unsupported algorithm, malformed envelope, wrong model
  binding, threshold failure/duplicate key, key rotation and revocation.
- Hash integrity and signature authenticity are separate claims in API/docs and both enforced by
  `ef_model_import_signed`.
