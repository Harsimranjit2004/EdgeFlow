# M2 Trust and Integrity Gate Matrix

**Policy:** ADR-0019 · **Evidence:** `docs/evidence/m2/trust-gate.json` and `docs/evidence/m2/m2-conformance.log`
**Platform executed:** macOS 26.6.2 arm64 (host) · **Mobile device lanes:** not executed

Status vocabulary: **Pass** (executed on declared host), **Unverified** (not executed/not claimed),
**N/A** (out of accepted scope, explicitly rejected).

| # | Threat / required property | Control / test case | Host arm64 | Android device | iOS device |
|---|---|---|---|---|---|
| 1 | Valid signed metadata accepted | `trust_valid_control`, unit BASE trusted | Pass | Unverified | Unverified |
| 2 | Forged signature rejected | `trust_forged_signature` | Pass | Unverified | Unverified |
| 3 | Unknown key / wrong publisher namespace | `trust_unknown_key` | Pass | Unverified | Unverified |
| 4 | Revoked key rejected | `trust_rotation_revocation`, unit rotation | Pass | Unverified | Unverified |
| 5 | Valid key rotation accepted (new key) | `trust_rotation_revocation`, unit rotation | Pass | Unverified | Unverified |
| 6 | Invalid rotation rejected | unit invalid rotations (alg/zero/dup/threshold) | Pass | Unverified | Unverified |
| 7 | Threshold failure / duplicate key cannot satisfy threshold | `trust_threshold`, unit threshold | Pass | Unverified | Unverified |
| 8 | Malformed envelope / non-canonical payload rejected | `trust_malformed_envelope`, `trust_bad_canonicalization` | Pass | Unverified | Unverified |
| 9 | Unsupported algorithm rejected | `trust_unsupported_algorithm` | Pass | Unverified | Unverified |
| 10 | Wrong model binding rejected | unit wrong-model-binding | Pass | Unverified | Unverified |
| 11 | Expired metadata rejected (boundary exact accepted, +1s rejected) | `trust_expiry_boundaries` | Pass | Unverified | Unverified |
| 12 | Not-yet-valid outside skew rejected / inside skew accepted | `trust_expiry_boundaries`, unit skew | Pass | Unverified | Unverified |
| 13 | Stale metadata replay rejected | `trust_replay_conflict_rollback` | Pass | Unverified | Unverified |
| 14 | Same-version same-digest idempotent | replay/unit tests | Pass | Unverified | Unverified |
| 15 | Same-version different-digest conflict | replay/unit tests | Pass | Unverified | Unverified |
| 16 | Security rollback epoch decrease rejected despite valid signature | `trust_replay_conflict_rollback` | Pass | Unverified | Unverified |
| 17 | Clock rollback beyond skew rejected | `trust_clock_rollback_and_durability` | Pass | Unverified | Unverified |
| 18 | Durable floors survive restart | `trust_clock_rollback_and_durability`, unit restart | Pass | Unverified | Unverified |
| 19 | Corrupt trust state fails closed | `trust_corrupt_state_recovery` | Pass | Unverified | Unverified |
| 20 | Explicit owner recovery reset (flag-gated) | `trust_corrupt_state_recovery`, unit reset | Pass | Unverified | Unverified |
| 21 | Expiry does not disable installed/active model offline | unit freshness/offline + pipeline active checks | Pass | Unverified | Unverified |
| 22 | Operational rollback separate from trust epoch | `operational_rollback_separate_from_trust_epoch` | Pass | Unverified | Unverified |
| 23 | RFC 8032 known-answer Ed25519 vectors | `ed25519_known_answer`, unit vectors 1 & 2 | Pass | Unverified | Unverified |
| 24 | Canonical manifest + signed payload stability | `manifest_and_signed_payload` | Pass | Unverified | Unverified |
| 25 | Single-byte tamper / truncation / extra bytes rejected | `integrity_streaming_exact_size_digest`, unit | Pass | Unverified | Unverified |
| 26 | Known-answer digest + large streaming bounded memory | unit 16 MiB (≈184 ms), metric in JSON | Pass | Unverified | Unverified |
| 27 | Resume identity mismatch rejected; retry succeeds | `resume_identity_binding` | Pass | Unverified | Unverified |
| 28 | Multi-artifact partial install rejected before commit | `multi_artifact_rejected`, unit multi-file partial | Pass | Unverified | Unverified |
| 29 | Archive traversal/absolute/unsafe paths rejected | `bundle_traversal_rejected`, unit path matrix | Pass | Unverified | Unverified |
| 30 | Archive links/devices/special entries rejected | `bundle_link_rejected`, unit types 1–7 | Pass | Unverified | Unverified |
| 31 | Archive duplicate normalized path rejected | `bundle_duplicate_rejected`, unit duplicate | Pass | Unverified | Unverified |
| 32 | Archive entry-count/size/total/depth/path limits enforced pre-extraction | `bundle_oversize_rejected`, unit limits | Pass | Unverified | Unverified |
| 33 | Malformed/truncated archive rejected, staging cleaned | `bundle_malformed_truncated_rejected`, unit | Pass | Unverified | Unverified |
| 34 | Inventory mismatch / same-size digest mismatch rejected + cleanup | `bundle_inventory_and_digest_rejected`, unit | Pass | Unverified | Unverified |
| 35 | Valid signed TAR bundle installs + activates + rollback | `signed_bundle_valid_control` | Pass | Unverified | Unverified |
| 36 | Trust failure happens before source/parser access | `pipeline_order_trust_before_parser_source` | Pass | Unverified | Unverified |
| 37 | Compatibility precheck before extraction | `signed_import_compat_before_extraction` | Pass | Unverified | Unverified |
| 38 | Digest mismatch leaves prior active model untouched | `signed_import_digest_mismatch_preserves_active` | Pass | Unverified | Unverified |
| 39 | Every rejected update preserves active model | `signed_import_active_preserved_after_attacks` + per-case checks | Pass | Unverified | Unverified |
| 40 | Full host regression suite | `ctest` 50/50 | Pass | — | — |
| 41 | Public ABI inventory matches headers | `check_public_abi.py` 57/57 | Pass | — | — |
| 42 | Log privacy scan | gate script marker scan | Pass | — | — |
| 43 | Compressed archive bomb / ratio limit | compressed formats rejected as unrecognized | N/A (scope) | N/A | N/A |
| 44 | TUF compliance / PKI root distribution | not implemented | N/A (not claimed) | N/A | N/A |
| 45 | ENOSPC / process-crash fault injection during extraction | not in slice (truncation/limit failures + staging cleanup tested) | Unverified | Unverified | Unverified |
