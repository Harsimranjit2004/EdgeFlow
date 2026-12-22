# M1-A02 — Local Registry and Discovery

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest` (registry group), `EdgeFlowModelAbiTest`

## Implemented
- `ef_model_registry_t` owns immutable records and lifecycle state under a mutex; artifact bytes are
  separate in storage (`blobs/<sha256>`).
- Persistence: `registry.meta` (atomic temp + fsync + rename) + `meta/<digest>.manifest` canonical
  manifest files; mutations persist then swap, so a failed write leaves state unchanged.
- Lookup `ef_model_lookup(model_id, version, variant)` and listing `ef_model_list(flags, offset,
  capacity, out, total)` with stable order `(model_id, version asc, variant)`.
- Remote catalogue candidate: `ef_model_catalog_discover(..., source_ref)` stores state
  `REMOTE_ONLY` (metadata only, excluded from default list, cannot be leased/activated).
- Corruption handling: unreadable/malformed `registry.meta` preserved under `quarantine/`, registry
  starts empty, reconcile reports `corrupt_metadata = 1`; missing/corrupt manifest metadata marks
  the record `QUARANTINED` with reason `METADATA_CORRUPT`.

## Evidence / acceptance
- Unit test covers register/discovery/order/pagination/idempotency/conflict, remote-only
  distinction, restart reload and corrupt metadata preservation.
- Every mutation is transactional (persist-then-swap); readers observe committed records only.
