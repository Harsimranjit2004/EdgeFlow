# M3-A02 — Runtime Capabilities and Provenance

**Status:** done (host/core; ADR-0020) · **Tests:** `EdgeFlowRuntimeCapabilitiesUnitTest`, `EdgeFlowRuntimeAbiTest`

## Implemented
- Additive `ef_runtime_capabilities_t` (`EF_RUNTIME_CAPABILITIES_VERSION = 1`):
  runtime_id/version/build_id/report_version/ABI/semver, provenance `source`,
  `confidence` (0..100), tri-state capability facts (`capability_state`),
  supported formats/precisions/dtypes, explicit `operator_inventory_known`,
  configured backend vs observed backend, canonical `snapshot_key`.
- ExecuTorch adapter snapshot: runtime `executorch`, version `1.5.0`, build
  identity derived from pinned commit `985c1cec` (`1.5.0+985c1cec` consistent
  with CMake build constants), source label, confidence 80, format `pte`,
  precision `fp32`, dtype float32, CPU capability SUPPORTED (evidence-backed),
  all other capability bits UNKNOWN (GPU/NPU/NNAPI/CoreML/XNNPACK/QNN/Vulkan/
  dynamic shapes/FP16 not proven), operator inventory UNKNOWN with zero listed
  ops, `configured_backend = "cpu"`, `observed_backend = "unknown"`.
  A configured/compiled CPU build path is never reported as observed placement.
- `ef_runtime_probe_capabilities` returns `EF_NOT_SUPPORTED` when no provider is
  registered (never a permissive default). `ef_runtime_capabilities_finalize`
  validates facts and computes `snapshot_key = SHA-256(canonical core text)`.
  Changing a fact invalidates validation until re-finalized.
- `ef_runtime_capabilities_serialize` deterministic canonical text includes all
  facts/provenance/backend labels/snapshot key. `ef_runtime_capabilities_is_stale`
  compares snapshot key and runtime identity (id/version/build/report).

## Evidence / acceptance
- Unit tests: validation rejection matrix (size/version/flags/empty ids/charset/
  confidence/ABI/formats duplicates/dtype/operator inventory consistency/
  tri-state/backend/source), deterministic finalize+serialize, configured vs
  observed distinction, key invalidation on fact change, staleness on
  version/build/runtime/fact changes.
- C11 conformance: live probe checks provenance/identity/tri-state/configured
  vs observed/key; serialization stability + small-buffer error; stale copy
  detection; malformed payload rejection; unavailable provider explicit.
