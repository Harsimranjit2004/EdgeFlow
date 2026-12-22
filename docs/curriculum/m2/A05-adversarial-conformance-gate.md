# M2-A05 — Adversarial Conformance and Release Gate

**Status:** done on host arm64; physical Android/iOS trust lanes **Unverified** (ADR-0019)
**Tests/evidence:** `EdgeFlowTrustAbiTest` (31 `M2_CASE` checks), `scripts/run_m2_trust_gate.py`,
`docs/evidence/m2/trust-gate.json`, `docs/evidence/m2/m2-conformance.log`

## Implemented
- `ef_model_import_signed` enforces the documented order: signed metadata verification + freshness/
  replay/rollback/clock policy → compatibility precheck (if snapshot) → artifact exact-size/SHA-256 or
  hardened TAR preflight+extraction → M1 validation/install/commit. `EF_UNTRUSTED` occurs before any
  source access; archive failures occur before any registry mutation.
- Gate script requires every negative control and valid control present and PASSing, runs both M2
  suites + full host `ctest` (50/50) + public ABI inventory (57/57), scans the collected log for
  private-key/password/credential markers, hashes test fixtures/sources/binaries, and writes JSON
  evidence with threat matrix, metrics, permitted claims and remaining risks. Missing control,
  failing case, privacy hit or test failure makes the gate exit non-zero.
- Every rejected update (forged/expired/tampered/traversal/oversize/duplicate/truncated/inventory/
  digest/resume/compat/multi-artifact) leaves the prior active model INSTALLED and active; valid
  controls install/activate/rollback successfully.

## Release gate outcome
- **Host arm64:** Pass for all implemented trust/integrity rows (see `docs/m2/trust-gate-matrix.md`).
- **Physical Android/iOS trust lanes:** Unverified (not executed).
- **Compressed archives:** Not applicable (rejected format).
- **TUF/PKI compliance:** Not claimed.
- Report with reviewer, claims, risks and artifact hashes: `docs/m2/trust-gate-report.md`;
  raw evidence in `docs/evidence/m2/`.
