# M2 — Trust and Integrity

**State:** `planned`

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
