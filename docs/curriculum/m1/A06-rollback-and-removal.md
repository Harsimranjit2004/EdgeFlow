# M1-A06 — Rollback and Removal

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest`, `EdgeFlowModelAbiTest`

## Implemented
- Operational rollback `ef_model_rollback(registry, model_id, target_version, variant,
  expected_generation, out_generation)`: target must exist, be `INSTALLED` and pass blob integrity
  (size + SHA-256) verification; then the activation pointer flips transactionally with `EF_STALE`
  generation check. Corrupt target → `EF_INTEGRITY`, record quarantined, previous pointer preserved
  unless it pointed at the corrupt record.
- Rollback is explicitly **operational**, not a publisher-authenticity or security anti-rollback
  floor (SEC01/SEC02 remain out of M1 scope).
- Removal `ef_model_remove(registry, model_id, version, variant, flags)`: missing → `EF_NOT_FOUND`;
  leased → `EF_PINNED`; active without `EF_MODEL_REMOVE_ALLOW_DEACTIVATE` → `EF_INVALID_STATE`;
  transient operation in progress → `EF_INVALID_STATE`; metadata commit happens before blob delete;
  a blob is deleted only when no remaining record references its content hash. Delete failure after
  commit returns `EF_RUNTIME_ERROR` and leaves an orphan for reconciliation.
- Deactivating via remove keeps the pointer generation monotonic for future activations.

## Evidence / acceptance
- Unit test covers rollback success/idempotency/missing target/corrupt target, pinned removal
  blocked until lease release, active removal rejection/flag, shared blob retention, blob deletion.
- C ABI test verifies same through public symbols and structured statuses.
