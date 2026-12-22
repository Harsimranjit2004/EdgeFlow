# ADR-0018 — Model management and local lifecycle (M1 core + public C ABI)

**Status:** Accepted
**Date:** 2026-12-21
**Scope:** M1-A01 … M1-A08 (host/core + additive public C ABI)
**Related:** ADR-0004 (ABI versioning), ADR-0011 (mobile facade boundary), ADR-0015/ADR-0017 (M0 closure)

## Context

M1 turns EdgeFlow from "one model file can run" into a model-management system:
immutable model identity and manifests (A01), a local registry and discovery (A02),
bundled/local import and delegated transfer integration (A03), validation/install and a
crash-consistent lifecycle state machine (A04), immutable versioning, update, activation and
lease pinning (A05), rollback and removal (A06), content-addressed caching, offline use and
artifact sharing (A07), and compatibility discovery/variants (A08).

The guides label proposed paths/names; this ADR records the approved choices. SEC01/SEC02
(publisher signatures, security anti-rollback floors) remain **out of M1 scope**: a hash proves
bytes match a digest, not who published them.

## Decisions

### Identity and manifest (A01)

* Logical key: `(model_id: [A-Za-z0-9._-]{1,64}, version: integer >= 1, variant: [A-Za-z0-9._-]{1,32})`.
  Variant identity dimensions are explicit manifest fields (`precision`, optional `backend`,
  `quality`) — never encoded only as a display-name suffix.
* `ef_model_manifest_t` (struct_version 1, schema_version 1) carries: model_id, version, variant,
  precision/backend/quality, license (required), optional SBOM ref, artifact inventory (1..4 entries:
  relative path, size, lowercase SHA-256), input/output tensor contracts (dtype, rank, dims), and
  constraints (format, min ABI, min runtime semver, runtime id, required precision/backend, required
  ops, capability bitmask).
* Validation rejects missing identity, version < 1, empty/invalid variant, malformed charset,
  duplicate artifact paths, path traversal, zero/overflow dimensions, malformed digest, size
  bounds, unknown capability bits and unknown critical flags. Unsupported struct/schema versions
  return `EF_NOT_SUPPORTED`.
* Canonical serialization (`edgeflow.model.manifest.v1`, fixed key order, LF line endings, `-`
  for empty optional values, artifacts sorted by path, required ops sorted + deduped) is hashed with
  SHA-256 to produce the manifest digest (`ef_model_manifest_digest`). Padding, artifact order and
  op order do not change identity.
* Registration: new key → `REGISTERED`; same key + same digest → idempotent; same key + different
  digest → `EF_CONFLICT`. Registration never implies installed/validated/ready.

### Registry, persistence and discovery (A02)

* One `ef_model_registry_t` owns the metadata and transitions under a mutex; artifact bytes live in
  storage. Queries return record snapshots; handles are opaque numeric tokens.
* Storage layout under `storage_root/`: `registry.meta` (atomic temp+fsync+rename), `meta/<digest>.manifest`
  (canonical immutable manifest text), `blobs/<sha256>` (content-addressed immutable bytes),
  `staging/` (partial writes), `quarantine/` (preserved corrupt metadata).
* `ef_model_lookup` / `ef_model_list` return stable order `(model_id, version asc, variant)` with
  offset/capacity pagination. Remote catalogue entries (`ef_model_catalog_discover`) are stored as
  `REMOTE_ONLY` and excluded from the default list; they never imply download/install/runtime readiness.
* Every mutation is persist-then-swap: a failed metadata write leaves the in-memory state unchanged.

### Import and delegated transfer (A03)

* `ef_model_import_file` covers bundled and local-file sources; it converges on the same
  validation/install pipeline.
* Platform transfer stays behind the provider: native adapter calls `ef_model_transfer_begin` /
  `progress` / `status` / `complete` / `cancel` / `fail` / `release`. No platform types or callbacks
  cross the C ABI. Duplicate concurrent transfers for the same key return `EF_CONFLICT`; late or
  duplicate completion on a finished token returns `EF_INVALID_STATE` and cannot commit twice.
* Progress normalizes `bytes_received <= total == declared artifact size`; mismatches are
  `EF_INVALID_ARGUMENT`. Cancellation returns the record to `REGISTERED`; failure to `FAILED`.

### Validation, installation and state machine (A04)

* Disk states: `REGISTERED → DOWNLOADING (remote) → VALIDATING → INSTALLING → INSTALLED`, with
  `FAILED`, `QUARANTINED`, `REMOTE_ONLY`. In-memory runtime-session state is separate (M0/M4).
* Validation order: manifest → optional capability snapshot (`ef_model_check_compatible` must be
  `COMPATIBLE`; unknown required facts are not supported) → artifact count (`>1` returns
  `EF_NOT_SUPPORTED` in this slice) → source exists/regular/size/digest → storage quota → staged
  copy with streaming SHA-256 + `fsync` → atomic rename into `blobs/<sha256>` → registry commit.
  Hash/size mismatch yields `EF_INTEGRITY` and the record ends `FAILED`.
* Commit boundaries: bytes are never mutated in place; an interruption before the registry commit
  leaves only an unreferenced blob/staging file, reported by reconciliation, and never replaces the
  previous active version.
* `ef_model_registry_reconcile` (also run at create): transient states → `FAILED`, installed records
  with missing/corrupt blobs → `QUARANTINED`, dangling active pointers cleared, leftover staging
  files removed, orphan blobs counted (preserved, not deleted), corrupt `registry.meta` preserved in
  `quarantine/`.

### Versioning, updates, activation and leases (A05)

* Versions are immutable; updates install a new version and then activate it. Failure before
  activation leaves the current pointer untouched.
* Activation pointer is per `(model_id, variant)` with a monotonic `generation`;
  `ef_model_activate` / `ef_model_rollback` take `expected_generation` (0 = any) and return
  `EF_STALE` on mismatch. Activating the already-active version is idempotent (same generation).
* `ef_model_acquire_lease` resolves `version == 0` to the active version at acquisition and pins
  that exact immutable version. In-flight leases never switch when the pointer moves; new
  acquisitions follow the committed pointer. Leases are process-lifetime pins (reconciled at restart).

### Rollback, removal (A06)

* Rollback is operational: it verifies the target is `INSTALLED` with intact blob bytes, then flips
  the activation pointer transactionally. It is not a publisher-authenticity or security
  anti-rollback floor (see out-of-scope note).
* Removal: unknown → `EF_NOT_FOUND`; leased → `EF_PINNED`; active without
  `EF_MODEL_REMOVE_ALLOW_DEACTIVATE` → `EF_INVALID_STATE`; transient state → `EF_INVALID_STATE`.
  Metadata commit precedes blob deletion; a blob is unlinked only when no remaining record
  references its content hash. Unlink failure returns `EF_RUNTIME_ERROR` and leaves an orphan for
  reconciliation.

### Caching, offline use and sharing (A07)

* Blobs are content-addressed; `unique_bytes` counts unique blob bytes once across references.
* Quota (`ef_model_cache_set_quota`, 0 = unlimited) is checked on install before writing; exceeding
  it yields `EF_QUOTA` and `FAILED` state. Install never auto-evicts.
* `ef_model_cache_evict(target_max_bytes)` plans eviction of unpinned, inactive installed records
  ordered by LRU rank asc then artifact size desc; if the target cannot be reached without touching
  active/pinned records, nothing is evicted and `EF_QUOTA` is returned. LRU rank is refreshed on
  install/activation/lease acquisition and persisted.
* Offline resolution uses only locally validated records (`lookup`/`acquire_lease`); remote-only
  entries never resolve. Artifact sharing is by immutable content identity only; loaded-session
  sharing is not claimed (requires runtime/session work).

### Compatibility discovery and variants (A08)

* `ef_capability_snapshot_t` carries provenance (`source`, `confidence`), runtime id/ABI/semver,
  supported formats/precisions/ops, per-capability **tri-state** (`UNKNOWN`/`UNSUPPORTED`/`SUPPORTED`)
  and optional expected I/O contracts.
* Hard constraints are checked first: format, runtime id, ABI, runtime min version, precision,
  required operators (absent = unsupported), required capability bits, backend mapping, expected I/O.
  `SUPPORTED` for all → `COMPATIBLE` (reasons 0); any hard failure → `INCOMPATIBLE`; otherwise any
  required `UNKNOWN` fact → `PROBE_NEEDED` (`EF_MODEL_REASON_CAPABILITY_UNKNOWN`). Unknown is never
  reported as supported.
* `ef_model_discover_compatible` evaluates every record; each variant is a separate immutable
  identity with its own contract/quality; no silent precision/backend/quality substitution.

### Public ABI (additive, ABI v1)

* New header `core/include/edgeflow/ef_model.h`, 26 new `ef_*` exports (inventory total 47 in
  `docs/mobile/abi-inventory.txt`; `MobileAbiInventoryTest` green). Approved names use `ef_model_*`
  rather than the illustrative `ef_catalog_*` names in the milestone draft.
* Five additive trailing status codes: `EF_CONFLICT` (12), `EF_PINNED` (13), `EF_INTEGRITY` (14),
  `EF_STALE` (15), `EF_QUOTA` (16). No existing status/struct/symbol changed; `EF_ABI_VERSION` stays 1.
* All entry points go through `edgeflow::error::boundary`; handles are tokens (never dereferenced);
  inputs are borrowed for the call; outputs are copied into caller structs; success clears the last
  error.

## Out of scope / explicit scope notes

* Publisher signatures and security rollback epochs (SEC01/SEC02) are not implemented; hashes are
  byte integrity only.
* Multi-artifact manifest metadata can be registered/canonicalized, but install of an
  `artifact_count > 1` bundle returns `EF_NOT_SUPPORTED` in this slice.
* JS/TS/Kotlin/Swift model-management facade methods are **not** added: `bindings/react-native`
  facades remain on the frozen 21-function M0 boundary (ADR-0011); exposing `ef_model_*` through the
  facades is a follow-up binding contract, not part of M1 core acceptance.
* Runtime inference/loading is untouched: M1 manages artifacts and metadata; M0 predictor paths are
  unchanged and do not consume registry records yet.

## Verification

* `EdgeFlowModelLifecycleTest` (C++ unit): manifest canonicalization/validation, registry,
  import/install/restart, versioning/leases/rollback/removal, cache/dedupe/eviction/reconcile,
  transfers, compatibility matrix/variants.
* `EdgeFlowModelAbiTest` (C11, public headers only): end-to-end public C ABI scenario, negative
  matrices, capacity/quota/pinned/stale/integrity conflicts, invalid handles, persistence reopen.
* Full host suite: `ctest` **48 / 48**; `MobileAbiInventoryTest` 47 header declarations == inventory.
* Evidence: `docs/evidence/m1/model-lifecycle.log`; curriculum pages `docs/curriculum/m1/`.
