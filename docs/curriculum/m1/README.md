# M1 — Model Lifecycle (core + public C ABI)

**Status:** complete for the core / public C ABI slice (2026-12-21) · **Decision:** `ADR-0018`
**Branch:** merged to `main` (formerly `m1-model-lifecycle`, merge commit `de37bf1`)

This package implements the eight proposed M1 assignments. The assignment numbering and guide
structure are proposed learning material; the contract that ships is `core/include/edgeflow/ef_model.h`
plus `core/src/model/` and is recorded in `docs/decisions/ADR-0018-model-management-m1.md`.

## Assignment map

| Assignment | Topic | Page | Implementation | Tests |
|---|---|---|---|---|
| A01 | Model identity and manifest | [A01](A01-model-identity-and-manifest.md) | `core/include/edgeflow/ef_model.h`, `core/src/model/model_manifest.cpp`, `sha256.cpp` | `EdgeFlowModelLifecycleTest`, `EdgeFlowModelAbiTest` |
| A02 | Local registry and discovery | [A02](A02-local-registry-and-discovery.md) | `core/src/model/model_registry.cpp` (persistence, lookup/list, catalogue) | both |
| A03 | Import and download integration | [A03](A03-import-and-download-integration.md) | `ef_model_import_file`, transfer token API (begin/progress/status/complete/cancel/fail/release) | both |
| A04 | Validation, installation, lifecycle | [A04](A04-validation-installation-lifecycle.md) | `install_locked`, staging/blob commit, reconcile | both |
| A05 | Versioning, updates, activation | [A05](A05-versioning-updates-activation.md) | activation pointer per `(model_id, variant)`, generation, leases | both |
| A06 | Rollback and removal | [A06](A06-rollback-and-removal.md) | `ef_model_rollback`, `ef_model_remove`, blob reachability | both |
| A07 | Caching, offline, sharing | [A07](A07-caching-offline-sharing.md) | content-addressed blobs, quota, LRU eviction, offline lookup | both |
| A08 | Compatibility, variants, conformance | [A08](A08-compatibility-variants-conformance.md) | `evaluate_compatibility`, `ef_model_check_compatible`, `ef_model_discover_compatible` | both |

## Public C ABI added (26 symbols, additive to ABI v1)

`ef_model_manifest_digest`, `ef_model_registry_create/destroy`, `ef_model_register`,
`ef_model_catalog_discover`, `ef_model_lookup`, `ef_model_list`, `ef_model_import_file`,
`ef_model_transfer_begin/progress/status/complete/cancel/fail/release`,
`ef_model_activate`, `ef_model_acquire_lease`, `ef_model_lease_release`, `ef_model_rollback`,
`ef_model_remove`, `ef_model_cache_stats/cache_set_quota/cache_evict`,
`ef_model_registry_reconcile`, `ef_model_check_compatible`, `ef_model_discover_compatible`.

Additive status codes: `EF_CONFLICT` (12), `EF_PINNED` (13), `EF_INTEGRITY` (14), `EF_STALE` (15),
`EF_QUOTA` (16). Inventory: 47 functions (`MobileAbiInventoryTest` green). No existing symbol,
struct or status changed; `EF_ABI_VERSION` stays 1.

## Verification

```bash
ctest --test-dir build -R "EdgeFlowModel" --output-on-failure   # 2 M1 tests
ctest --test-dir build                                          # 48 / 48
python3 scripts/check_public_abi.py                             # 47 == 47
```

Evidence: `docs/evidence/m1/model-lifecycle.log`.

## Scope notes (honest boundaries)

* Publisher authenticity and security anti-rollback floors (SEC01/SEC02) are **out of M1** — the
  manifest digest is byte integrity only.
* Multi-artifact metadata registers/canonicalizes, but installing `artifact_count > 1` returns
  `EF_NOT_SUPPORTED` in this slice.
* JS/TS/Kotlin/Swift model-management facade methods are not added; the W7 facades remain on the
  frozen 21-function M0 boundary (ADR-0011). Facade exposure is a follow-up binding contract.
* The M0 predictor path is untouched and does not yet resolve records from the registry.
