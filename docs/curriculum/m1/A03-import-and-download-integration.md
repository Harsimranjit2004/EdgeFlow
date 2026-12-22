# M1-A03 — Import and Download Integration

**Status:** done for the core/ABI boundary (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest`, `EdgeFlowModelAbiTest`

## Implemented
- Bundled/local import: `ef_model_import_file(registry, manifest, snapshot_or_NULL, source_path, out)`
  routes into the same validation/install pipeline as remote completion.
- Delegated transfer contract (platform provider owns bytes): `ef_model_transfer_begin` →
  `progress` → `status` → `complete` / `cancel` / `fail` → `release` (opaque token handles).
- No callbacks or platform types cross the C ABI; provider adapters call the explicit entry points.
- Dedupe: duplicate concurrent transfer for the same key → `EF_CONFLICT`; repeat `complete` on a
  finished token → `EF_INVALID_STATE` (cannot commit twice); cancelled → `REGISTERED`; failed →
  `FAILED`; transfer of an already-installed version → `EF_INVALID_STATE`.
- Progress normalization validates `bytes_received <= total == declared artifact size`.
- Completion is only a handoff: validation/installation owns the transition to `INSTALLED`;
  transfer completion never implies compatible/ready.

## Evidence / acceptance
- Unit + C ABI tests cover begin/duplicate/progress bounds/status/complete/duplicate callback/
  cancel/fail/release lifecycle and non-publication of output before install.
- Scope: platform transport (WorkManager/URLSession) is out of the host core; native adapters call
  this contract (facade/binding exposure remains a follow-up contract per ADR-0018).
