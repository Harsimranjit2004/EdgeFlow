# M1-A05 — Versioning, Updates, and Activation

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest`, `EdgeFlowModelAbiTest`

## Implemented
- Versions are immutable integer identities; user-facing labels are not authoritative identity.
- Update = discover/import → validate → install new version → activate. Failure before activation
  leaves the current pointer untouched. Same key/hash is idempotent; conflicting bytes under one
  identity are rejected (`EF_CONFLICT` / `EF_INTEGRITY`).
- Activation pointer is per `(model_id, variant)` with monotonic `generation`;
  `ef_model_activate(..., expected_generation, out_generation)` returns `EF_STALE` on mismatch and
  is idempotent when the target is already active. Pointer flip + generation commit are one persisted
  transaction.
- Leases: `ef_model_acquire_lease(..., version == 0)` resolves the active pointer at acquisition and
  pins that exact immutable version; `ef_model_lease_release` drops the pin. In-flight leases stay
  on their version while new acquisitions follow the committed pointer.
- LRU rank refreshed on install/activation/lease acquisition and persisted.

## Evidence / acceptance
- Unit test: activate v1 → idempotent → stale generation rejected → lease pinned v1 → activate v2 →
  old lease still v1, new lease resolves v2. C ABI test repeats the flow through public functions.
- Run reproducibility: pinned records carry exact version + manifest digest.
