# ADR-0019 — Trust and integrity (M2 host/core slice)

**Status:** Accepted (owner-approved policy choices)
**Date:** 2026-12-21
**Owner / approver:** Harsimranjit Singh (repository owner)
**Scope:** M2-A01 … M2-A05 on host/core + additive public C ABI
**Related:** ADR-0004 (ABI policy), ADR-0018 (M1 model management), ADR-0011 (facade boundary)

## Context

M1 deliberately left publisher signatures and security anti-rollback out of scope. M2 adds
publisher authenticity for signed metadata (SEC01), artifact integrity hardening (SEC02),
freshness/replay/rollback policy (SEC12), hardened archive extraction/staging, and an adversarial
release gate. The M2 guides call these proposals until approved; this ADR records the approved
choices. **No TUF compliance is claimed** (no root/timestamp/snapshot/targets roles or client
workflow were adopted); trust roots are pinned by the embedding app, not fetched over a network.

## Threat model (attacker goals)

Forged publisher signature; modified manifest/metadata; stale, expired or replayed signed metadata;
security rollback epoch downgrade; compromised/revoked key; untrusted local file/bytes; archive
path escape (traversal/absolute/link), duplicate path, decompression/expansion bomb, entry-count or
size exhaustion; TOCTOU replacement; resume mixing bytes from different artifact identities; and
parser/installer exposure before authentication. Protected invariants: invalid evidence fails closed
with structured outcomes; previously active installed model stays usable and unchanged; no partial
state becomes active; no secret material in logs or test artifacts.

## Decisions

### Trust roots, algorithms and signed metadata (A01)

* **Algorithm:** Ed25519 (RFC 8032) only, verified through a vendored public-domain TweetNaCl
  implementation (`core/src/trust/third_party/tweetnacl.{c,h}`). Any other algorithm string returns
  `EF_TRUST_VERDICT_UNSUPPORTED_ALGORITHM`. RFC 8032 known-answer vectors #1/#2 are in the tests.
* **Trust roots:** `ef_trust_key_t` entries `(publisher_id, key_id, algorithm="ed25519",
  public_key[32], state=ACTIVE|REVOKED)` pinned by the embedding app via
  `ef_trust_store_create` / `ef_trust_store_update_roots`. Threshold = number of **distinct active
  keys** required; duplicate key ids cannot satisfy it. The envelope fails closed on any unknown,
  revoked, malformed or invalid signature (no partially-trusted envelope).
* **Rotation/revocation runbook:** ship a new trust root with the new key active and the old key
  marked `EF_TRUST_KEY_REVOKED` via `ef_trust_store_update_roots`; publish metadata signed by the
  new key; old-key metadata is rejected `REVOKED`; recovery from a mis-signed release is an owner
  action with the explicit reset flag below. Duplicate keys, zero keys, unsupported algorithms and
  invalid thresholds are rejected at root-update time.
* **Canonical signed payload** (deterministic text, not RFC 8785 JSON — recorded deviation because
  M1 already has deterministic canonical bytes and no JSON parser):
  ```
  edgeflow.signed.manifest.v1
  publisher_id=<publisher_id>
  metadata_version=<uint64>
  rollback_epoch=<uint64>
  issued_at=<int64 unix>
  expires_at=<int64 unix>
  manifest_sha256=<M1 canonical manifest digest>
  <M1 canonical manifest bytes>
  ```
  `ef_trust_signed_payload` emits these exact bytes; each signature is Ed25519 over them. The
  signature therefore covers publisher, freshness/rollback fields and the complete model identity,
  artifact inventory/digests/sizes, runtime/I/O constraints and variant dimensions. Malformed fields
  return `MALFORMED`; signatures over non-canonical bytes fail `UNTRUSTED`. Authorization is per
  published namespace (`publisher_id`); a key enrolled for one publisher is `UNKNOWN_KEY` for another.
* **Verdicts** (`ef_trust_verdict_t`): `TRUSTED`, `UNTRUSTED`, `MALFORMED`, `UNKNOWN_KEY`, `REVOKED`,
  `EXPIRED`, `NOT_YET_VALID`, `THRESHOLD_FAILED`, `REPLAY`, `CONFLICT`, `ROLLBACK_REJECTED`,
  `CLOCK_ROLLBACK`, `UNSUPPORTED_ALGORITHM`, `POLICY_REJECTED`, with a bounded `reason` string and
  provenance (`valid_signatures`, `required_signatures`, `key_id`, digests). Secret key material is
  never accepted or logged; verification public keys are public inputs.

### Freshness, replay and rollback policy (A03)

* Freshness fields are inside the signed payload. Caller supplies `now_unix` (deterministic fake
  clocks in tests); no hidden wall clock in policy.
* Policy: expired when `now > expires_at` (boundary accepted); future-dated when
  `issued_at > now + max_clock_skew_seconds` → `NOT_YET_VALID`.
* Durable per-publisher floors in `<storage_root>/trust.meta` (atomic temp + fsync + rename):
  `metadata_version`, `rollback_epoch`, `last_observed_time`, `metadata_digest` (SHA-256 of canonical
  signed payload). Rules after signature success: lower `metadata_version` → `REPLAY`; same version
  + same digest → idempotent `TRUSTED`; same version + different digest → `CONFLICT`;
  `rollback_epoch < floor` → `ROLLBACK_REJECTED` (even with a valid signature); clock moving back by
  more than skew → `CLOCK_ROLLBACK`. Floors only advance on `TRUSTED`; rejected metadata cannot
  lower them.
* Corrupt `trust.meta` is preserved as `trust.meta.corrupt.<nonce>` and the store fails closed
  (`POLICY_REJECTED`) until an explicit owner-approved `ef_trust_store_reset_state` with
  `EF_TRUST_RESET_APPROVED` clears floors/corruption (returning previous maxima for audit). Floors
  survive restart, app-level state is never implicitly reset.
* Expiry governs **new metadata acceptance**. An already installed/active artifact remains
  installed/leaseable offline (tested); M1 activation is not secretly disabled by expiry.
* **M1 operational rollback is separate** from the security epoch: `ef_model_rollback` to an older
  still-installed artifact continues to work regardless of the signed rollback epoch floor (tested).
* Unknown/untrusted state is never treated as permission to downgrade.

### Artifact integrity (A02)

* Adopted policy: whole-file SHA-256 bound to exact byte size for each artifact; **no chunk digests**
  in this slice (recorded decision). Verification streams with a fixed 64 KiB buffer.
* `ef_integrity_verify_file` returns expected/actual size and SHA-256 plus `verified`; single-byte
  tamper, truncation, extra bytes, missing file and malformed digest are distinct outcomes. Measured
  host cost: 16 MiB fixture hashed in ~184 ms (`TRUST_METRIC` in gate evidence) with bounded memory.
* Resume/retry is bound to one transfer token's manifest artifact identity (M1); completion always
  recomputes exact size + full digest. A mismatched identity cannot combine bytes; failure discards
  staging and leaves active state untouched. Multi-artifact install is rejected (`EF_NOT_SUPPORTED`)
  before any commit because the M1 single-tensor/single-artifact path is the supported slice; an
  archive must match the manifest inventory exactly (missing/extra files rejected preflight).
* A hash match is never described as publisher authenticity; both checks are required by the signed
  import pipeline.

### Hardened archive extraction and staging (A04)

* Accepted bundle format in this slice: **uncompressed POSIX ustar TAR** only (magic `ustar\0`,
  version `00`, regular-file entries only). Compressed archives (gzip/zip/etc.) and directories,
  symlinks, hardlinks, devices, FIFOs and other entry types are rejected before extraction.
  Compression-ratio bombs are therefore not applicable; declared-size/count/total bombs are rejected
  in preflight. This is an explicit scope boundary, not a claim of compressed-archive support.
* Preflight pass before any write: header checksum, format, regular-file type, strict octal size,
  bounded entry count (`64`), per-entry size (`256 MiB`), total expanded size (`512 MiB`), path length
  (`128`), depth (`8`), normalized relative paths (reject absolute, `..`, `.`/empty segments,
  backslash, colon/drive, NUL, non-zero padding, reserved Windows device names), duplicate normalized
  paths, truncation/trailing garbage, and exact inventory match (path + declared size) against the
  manifest artifact list.
* Extraction: private `mkdtemp` staging directory (0700) under registry `staging/`; paths walked with
  `openat(O_DIRECTORY|O_NOFOLLOW)` + `mkdirat`; files opened `O_CREAT|O_EXCL|O_NOFOLLOW` 0600 with
  `fstat` regular-file/`st_nlink==1` check; streaming read with SHA-256 while writing; exact byte
  count; `fsync`; post-extraction reopen (no-follow) verifying size + SHA-256 for every file. Any
  failure removes only this operation's staging directory; the archive is rejected
  (`EF_ARCHIVE_REJECTED` or `EF_INTEGRITY` for content mismatch) and the known-good active model is
  preserved. Staging handoff then goes through M1's atomic content-addressed install/commit; active
  blobs are never overwritten in place.

### Verified import pipeline order (A05)

`ef_model_import_signed` enforces:

1. Signed metadata verification + freshness/replay/rollback/clock policy (`EF_UNTRUSTED`; source path
   and registry untouched — verified with a missing source path and forged/expired metadata).
2. Runtime compatibility precheck when a snapshot is supplied (`EF_NOT_SUPPORTED` before
   extraction/install; unknown capability still `PROBE_NEEDED`, not supported).
3. Artifact integrity: direct file exact size + SHA-256 (`EF_INTEGRITY`), or for
   `EF_MODEL_IMPORT_SOURCE_ARCHIVE_TAR` hardened TAR preflight + extraction + inventory verification
   (`EF_ARCHIVE_REJECTED` / `EF_INTEGRITY`). Multi-artifact manifests return `EF_NOT_SUPPORTED`
   before extraction.
4. M1 validation/install/commit (registry state machine, content-addressed blob, atomic metadata).
   Every failure above leaves the previous active version untouched.

### Public ABI (additive v1)

New header `core/include/edgeflow/ef_trust.h` with 10 additive exports:

`ef_trust_signed_payload`, `ef_trust_verify_ed25519`, `ef_trust_store_create`,
`ef_trust_store_destroy`, `ef_trust_store_update_roots`, `ef_trust_store_reset_state`,
`ef_trust_store_get_state`, `ef_trust_verify_manifest`, `ef_integrity_verify_file`,
`ef_model_import_signed`.

Two additive trailing status codes: `EF_UNTRUSTED` (17), `EF_ARCHIVE_REJECTED` (18). Existing M0/M1
symbols, structs and constants are unchanged; `EF_ABI_VERSION` stays 1. Inventory total **57**
(`MobileAbiInventoryTest` green). All entry points go through `error::boundary`; handles are opaque
tokens; `out_verdict` is a structured report.

## Out of scope / explicit scope limitations

* No TUF implementation/claim, no PKI/key-distribution service, no network trust-root fetch.
* Compressed archives and multi-artifact installs are not supported in this slice.
* Physical Android/iOS trust lanes were **not executed**; gate evidence is host arm64 only and labels
  mobile device rows **Unverified**. M1's waived Android device rows remain deferred.
* JS/TS/Kotlin/Swift binding exposure of trust APIs is not added; facades remain on the frozen
  21-function M0 boundary.
* No formal security certification or full device-threat coverage is claimed.

## Verification

* `EdgeFlowTrustIntegrityTest` (unit): RFC 8032 vectors, canonical payload, all signature verdicts,
  threshold/rotation/revocation, expiry boundary/skew, replay/conflict/epoch/clock, corruption +
  recovery reset, integrity tamper/truncation/extra/large streaming, TAR adversarial corpus
  (traversal/absolute/link/special/duplicate/limits/malformed/truncated/inventory/digest/cleanup).
* `EdgeFlowTrustAbiTest` (C11, public headers only): 31 M2_CASE checks incl. valid controls,
  pipeline order, active-preservation after every rejected update, archive adversarial matrix,
  identity-bound resume, multi-artifact rejection.
* `scripts/run_m2_trust_gate.py`: requires all negative controls + valid controls, runs full host
  `ctest` (**50 / 50**), public ABI inventory (**57 / 57**), log privacy scan, artifact/source hashes;
  writes `docs/evidence/m2/trust-gate.json` + `docs/evidence/m2/m2-conformance.log`.
* Gate report: `docs/m2/trust-gate-report.md`; matrix: `docs/m2/trust-gate-matrix.md`.
