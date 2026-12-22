# M2 — Trust and Integrity (host/core slice)

**Status:** core + public C ABI complete on the host matrix (2026-12-21) · **Decision:** `ADR-0019`
**Branch:** merged to `main` (formerly `m2-trust-integrity`, stacked on M1; merge commit `288496e`)

The five proposed M2 assignments are implemented and adversarially tested for host arm64. Physical
Android/iOS trust lanes were not executed and are recorded **Unverified**; compressed archives and
TUF/PKI are explicitly out of scope.

## Assignment map

| Assignment | Topic | Page | Implementation | Tests / evidence |
|---|---|---|---|---|
| A01 | Trust roots and signed metadata | [A01](A01-trust-roots-signed-metadata.md) | `core/include/edgeflow/ef_trust.h`, `core/src/trust/{ed25519,trust_verify}.cpp`, `core/src/trust/third_party/tweetnacl.*` | `EdgeFlowTrustIntegrityTest`, `EdgeFlowTrustAbiTest` |
| A02 | Artifact integrity and streaming digests | [A02](A02-artifact-integrity-streaming.md) | `core/src/trust/integrity.cpp`, M1 staged install + resume identity binding | both |
| A03 | Freshness, replay, rollback policy | [A03](A03-freshness-replay-rollback.md) | `core/src/trust/trust_store.cpp` (`trust.meta` floors, reset recovery) | both |
| A04 | Hardened archive extraction/staging | [A04](A04-hardened-archive-extraction.md) | `core/src/trust/archive.cpp` (uncompressed ustar TAR, preflight/extract/verify) | both |
| A05 | Adversarial conformance and release gate | [A05](A05-adversarial-conformance-gate.md) | `core/src/api/c_api_trust.cpp` pipeline, `scripts/run_m2_trust_gate.py` | `docs/evidence/m2/`, gate report |

## Public C ABI added (10 symbols, additive to ABI v1)

`ef_trust_signed_payload`, `ef_trust_verify_ed25519`, `ef_trust_store_create/destroy/update_roots/
reset_state/get_state`, `ef_trust_verify_manifest`, `ef_integrity_verify_file`,
`ef_model_import_signed`. Additive status codes: `EF_UNTRUSTED` (17), `EF_ARCHIVE_REJECTED` (18).
Inventory: **57** functions (`MobileAbiInventoryTest` green).

## Verification

```bash
ctest --test-dir build -R "EdgeFlowTrust" --output-on-failure   # 2 M2 tests
python3 scripts/run_m2_trust_gate.py                             # full adversarial gate
ctest --test-dir build                                           # 50 / 50
python3 scripts/check_public_abi.py                              # 57 == 57
```

Evidence: `docs/evidence/m2/trust-gate.json`, `docs/evidence/m2/m2-conformance.log`; report:
`docs/m2/trust-gate-report.md`; matrix: `docs/m2/trust-gate-matrix.md`.

## Key boundaries

* Ed25519 signatures over deterministic canonical signed bytes (not RFC 8785 JSON; not TUF).
* Trust roots are app-pinned (`create`/`update_roots`); no network root distribution/PKI.
* Durable floors live in `<storage_root>/trust.meta`; corrupt state fails closed until an explicit
  owner-approved reset.
* Whole-file SHA-256 + exact size with a fixed 64 KiB streaming buffer; no chunk digests.
* Archive format: uncompressed POSIX ustar TAR regular files only; compressed archives, links,
  devices, directories and duplicates are rejected. Multi-artifact installs return `EF_NOT_SUPPORTED`.
* M1 operational rollback remains separate from the security rollback epoch.
* Physical Android/iOS trust lanes and binding facade exposure are not part of this evidence.
