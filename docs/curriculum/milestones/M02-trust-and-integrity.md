# M2 — Trust and Integrity

**State:** `done` on host/core + public C ABI (ADR-0019, 2026-12-21; physical mobile trust lanes Unverified; compressed archives excluded)

Signed metadata, hashes, expiry, anti-rollback and secure artifact handling.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Cryptographic Foundations |  | proposed |
| W2 | Manifest and Signature Verification |  | proposed |
| W3 | Secure Artifact Installation |  | proposed |
| W4 | Rollback and Archive Security |  | proposed |

## What this milestone must contain

- Every artifact is verified against a digest before a single byte is executed
- Archive extraction is path-traversal and expansion-limit safe
- Signature failure, expiry, and rollback attempts are distinguishable error codes

## Exit criteria

- `DIGEST_MISMATCH`, `SIGNATURE_INVALID`, `MANIFEST_EXPIRED`, `ROLLBACK_BLOCKED` are reachable and tested
- Malicious archives (zip-slip, symlink, zip-bomb) are rejected by conformance fixtures
- Verification happens before staging commit, not after

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-21)

* Public header: `core/include/edgeflow/ef_trust.h`; core: `core/src/trust/`;
  API wrappers/orchestration: `core/src/api/c_api_trust.cpp`.
* Decision record: `docs/decisions/ADR-0019-m2-trust-integrity.md`.
* Assignment docs: [docs/curriculum/m2/README.md](../m2/README.md) (A01–A05).
* Tests/gate: `EdgeFlowTrustIntegrityTest`, `EdgeFlowTrustAbiTest`,
  `scripts/run_m2_trust_gate.py`; full host `ctest` 50/50; evidence `docs/evidence/m2/`.
* Gate report/matrix: `docs/m2/trust-gate-report.md`, `docs/m2/trust-gate-matrix.md`.
* Explicit scope notes: Ed25519 + deterministic canonical payload (not TUF/JSON); trust roots
  app-pinned; uncompressed ustar TAR only; multi-artifact install rejected; physical Android/iOS
  trust lanes Unverified.
