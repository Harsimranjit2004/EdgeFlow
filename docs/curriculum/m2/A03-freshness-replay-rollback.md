# M2-A03 — Freshness, Replay, and Rollback Policy

**Status:** done on host/core + public C ABI (ADR-0019) · **Tests:** `EdgeFlowTrustIntegrityTest`, `EdgeFlowTrustAbiTest`

## Implemented
- Signed freshness/rollback fields: `issued_at_unix`, `expires_at_unix`, `metadata_version`,
  `rollback_epoch` (security floor; distinct from M1 integer model version).
- Caller-supplied `now_unix` (deterministic fake clocks). Policy: `now > expires_at` → `EXPIRED`
  (exact boundary accepted); `issued_at > now + max_clock_skew_seconds` → `NOT_YET_VALID`.
- Durable per-publisher floors in `<storage_root>/trust.meta` (atomic temp + fsync + rename):
  metadata version, rollback epoch, last observed time, payload digest; survive restart.
- Monotonic rules after signature success: lower version → `REPLAY`; same version + same digest →
  idempotent `TRUSTED`; same version + different digest → `CONFLICT`; epoch below floor →
  `ROLLBACK_REJECTED`; clock back beyond skew → `CLOCK_ROLLBACK`. Rejections never lower floors.
- Corrupt persistent state is preserved in `quarantine`-style file (`trust.meta.corrupt.*`) and
  fails closed (`POLICY_REJECTED`) until explicit owner recovery `ef_trust_store_reset_state` with
  `EF_TRUST_RESET_APPROVED`; previous maxima returned; reset without flag rejected.
- Expiry applies to new metadata acceptance; already installed/active artifacts remain usable
  offline. M1 operational rollback (`ef_model_rollback`) remains separate and still works after the
  security epoch advances.

## Evidence / acceptance
- Tests cover expiry boundary/one-second past, future within/outside skew, idempotent replay,
  conflicting same-version metadata, stale replay after restart, epoch downgrade with valid signature,
  clock rollback, corrupt state fail-closed + reset, and operational rollback vs trust epoch
  separation. Stale/downgraded metadata cannot alter the active model.
