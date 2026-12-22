# M1-A04 — Validation, Installation, and Lifecycle State Machine

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest`, `EdgeFlowModelAbiTest`

## Implemented
- Disk state machine: `REGISTERED → DOWNLOADING (remote) → VALIDATING → INSTALLING → INSTALLED`,
  with `FAILED`, `QUARANTINED`, `REMOTE_ONLY`; in-memory runtime session state is separate.
- Validation order: manifest (schema/bounds/contract) → optional capability snapshot (must be
  `COMPATIBLE`; unknown required facts are not accepted) → artifact count (multi-file install
  returns `EF_NOT_SUPPORTED` in this slice) → source exists/size/SHA-256 → quota → staged copy with
  streaming SHA-256 + `fsync` → atomic rename into `blobs/<sha256>` → registry commit.
- Structured rejections: `EF_INVALID_ARGUMENT`, `EF_NOT_SUPPORTED`, `EF_NOT_FOUND`, `EF_INTEGRITY`,
  `EF_QUOTA`, `EF_CONFLICT`; failed candidate ends `FAILED`, never `INSTALLED`/active.
- Crash consistency: immutable bytes never overwritten in place; interruption before the metadata
  commit leaves an unreferenced blob/staging file. `ef_model_registry_reconcile` (also run at
  create) recovers transient states to `FAILED`, quarantines missing/corrupt installed blobs,
  clears dangling active pointers, removes leftover staging files, counts orphan blobs
  (preserved, reported) and never promotes incomplete candidates.

## Evidence / acceptance
- Unit tests: digest mismatch, missing file, multi-artifact rejection, snapshot rejection, quota
  rejection, restart reload, corrupt blob → `QUARANTINED`, corrupt registry → preserved + empty,
  orphan staging/blob reconcile, transient transfer state → `FAILED`.
- C ABI test exercises the same public-path outcomes; active pointer never remains dangling.
