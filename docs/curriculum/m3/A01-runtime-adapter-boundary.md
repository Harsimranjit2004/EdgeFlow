# M3-A01 — Runtime Adapter Boundary and Lifecycle

**Status:** done (host/core; ADR-0020) · **Tests:** `EdgeFlowRuntimeAdapterUnitTest`

## Implemented
- Explicit internal seam `core/src/adapter/runtime_adapter.h`: `RuntimeAdapter`
  with identity, `probe`, `validate(pinned)`, `load(same pinned)`, `warm`,
  `execute(borrowed input -> owned output)`, `close` and states
  `Created -> Validated -> Loaded -> Closed` (close idempotent, release in
  reverse dependency order). `PinnedModelArtifact` carries exact
  model/version/variant/manifest digest/artifact path/sha/size/format.
- `RuntimeAdapterExecution` bridges the seam to the M0 `ExecutionInterface`
  consumed by `Predictor`; Predictor serialises calls; bridge closes the
  adapter on destruction if needed.
- Process-wide provider (`runtime_provider.h/.cpp`) registers an opaque adapter
  factory + capability probe from the ExecuTorch translation unit; no public
  vendor selector; core library stays runtime-free.
- Contract rules documented: adapters synchronous at the core boundary;
  external serialisation of warm/execute/close; no callbacks; vendor types
  private to adapter implementation; partial failures leave previous state and
  clean up exactly once; failed execute resets `*out_output` (no partial output).

## Evidence / acceptance
- Fake adapter tests cover valid lifecycle, out-of-order calls
  (`EF_INVALID_STATE`), pinned mismatch on load, validate failure/load failure/
  warm failure/execute failure status+message propagation, state recovery,
  cleanup count, duplicate close idempotence, output buffer independence after
  later calls and close, bridge errors (`StatusError` with exact status), and
  provider set/clear/unavailable behaviour.
- Public headers compile as C11 without ExecuTorch include paths (gate token scan
  + `EdgeFlowRuntimeAbiTest`); runtime identity/probe available without exposing
  vendor headers.
- Handoff: pinned artifact identity flows resolver -> `ef_runtime_predictor_create`
  -> adapter validate/load -> execution; adapter never looks up `latest` or
  downloads.
