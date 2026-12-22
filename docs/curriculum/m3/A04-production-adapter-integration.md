# M3-A04 — Production Runtime Adapter Integration

**Status:** done (host arm64; ADR-0020) · **Tests:** `EdgeFlowRuntimeAbiTest`

## Implemented
- `ExecuTorchRuntimeAdapter` (`core/src/adapter/executorch/executorch_runtime_adapter.{h,cpp}`)
  implements the M3 lifecycle seam over the existing ExecuTorch 1.5.0 adapter
  (`985c1cec` host Debug archives; same runtime identity as M0).
  `validate` checks pinned identity/format `pte`/file regular/exact size;
  `load` constructs the real adapter and captures runtime tensor specs; `warm`
  delegates; `execute` returns an EdgeFlow-owned output copy and maps all
  failures to stable statuses with safe causes; `close` releases runtime
  objects and is idempotent. No ExecuTorch type appears in headers beyond the
  private adapter implementation.
- `register_builtin_runtime_provider` / `clear_builtin_runtime_provider` register
  the adapter factory and capability probe; `ef_runtime_probe_capabilities` and
  `ef_runtime_resolve_model` consume it; unavailable provider is explicit.
- `ef_runtime_predictor_create` re-verifies the registry record state/digest/
  artifact path/sha/size, runtime identity, live snapshot key, validates+loads
  the pinned artifact, verifies runtime-declared input/output contracts against
  the pinned manifest (dtype, rank, sequence dims) and rejects disagreement with
  `EF_NOT_SUPPORTED` after closing the adapter, then registers a standard M0
  `ef_predictor_t` over `RuntimeAdapterExecution`. Existing M0 public predictor
  functions run unchanged on it.
- Failure cleanup: validation/load/contract failures close partial adapter state;
  stale pin/record/runtime/snapshot returns `EF_STALE`; vanished record
  `EF_NOT_FOUND`; decode/execute/output errors return stable statuses and no
  partial output.
- Pinned identity is checked before load and never re-resolved from `latest`;
  adapter does not mutate registry records.

## Evidence / acceptance
- Real TinyCNN (`models/tinycnn.pte`, sha256 `b1b35f77…8c3`, 26,024 B) imported
  through M2 `ef_model_import_signed` with M3 non-production fixtures, resolved
  pinned (`tinycnn` v1 `fp32`), loaded via the provider and executed through
  `ef_predictor_predict`: output matches `models/expected.f32` within
  atol 1e-5 / rtol 1e-4 (max abs error `2.23517418e-08` on host arm64).
- Warm-up, input/output specs ([1,3,32,32]→[1,10] float32), second run, repeated
  create/load/run/destroy, and retained first output buffer after later call and
  predictor destruction all verified.
- Adapter/manifest contract disagreement rejected pre-execution; stale pin
  rejected; missing provider explicit; no exceptions cross C ABI.
- Host success is **not** Android/iOS evidence; mobile lanes remain Unverified.
