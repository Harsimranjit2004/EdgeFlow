# M1-A08 — Compatibility Discovery, Variants, and M1 Conformance

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest` (compatibility group),
`EdgeFlowModelAbiTest`, plus integrated M1 scenario across both

## Implemented
- `ef_capability_snapshot_t`: provenance (`source`, `confidence`), runtime id/ABI/semver, supported
  formats/precisions/ops lists, per-capability tri-state (`UNKNOWN`/`UNSUPPORTED`/`SUPPORTED`),
  optional expected I/O contracts. Invalid snapshots rejected (`EF_INVALID_ARGUMENT`/`EF_NOT_SUPPORTED`).
- `ef_model_check_compatible` / `ef_model_discover_compatible`: hard constraints first (format,
  runtime id, ABI, runtime min version, precision, required ops, required capability bits, backend
  mapping, expected I/O). All proven supported → `COMPATIBLE` (reasons 0); any hard failure →
  `INCOMPATIBLE`; otherwise any required `UNKNOWN` fact → `PROBE_NEEDED` with
  `CAPABILITY_UNKNOWN`. Unknown is never reported as supported.
- Result carries state, verdict, reason bitmask, provenance (`source`, `confidence`) and variant
  dimensions (`precision`, `backend`, `quality`).
- Variants are distinct immutable identities (`(model_id, version, variant)`); discovery returns each
  separately — no silent precision/quality/backend substitution. Discovery capacity semantics:
  partial fill + `EF_RESOURCE_EXHAUSTED` with full `out_total`.

## Evidence / acceptance
- Unit test: tri-state unknown → probe-needed, unsupported → incompatible, missing op, wrong format,
  runtime mismatch, version too old, ABI/IO mismatch, variant separation (`fp32` compatible while
  `int8` incompatible), capacity partial + total.
- C11 conformance test runs the integrated M1 scenario through public headers only: register →
  discover/catalogue → import/install → activate/lease → update → rollback → removal → cache/evict →
  transfer → compatibility → reconcile → persistence reopen.
- `ctest`: 48/48; `MobileAbiInventoryTest`: 47/47.
