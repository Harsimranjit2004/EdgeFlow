# W3 A06 — Method Execution and Error Mapping

**State:** `done`

Run the bound Method synchronously and translate every ExecuTorch failure into the stable EdgeFlow
status vocabulary.

## Error mapping (`map_et_error`)

| ExecuTorch `Error` | `ef_status_t` |
|---|---|
| `Ok` | `EF_OK` |
| `InvalidArgument`, `InvalidType`, `InvalidState` | `EF_INVALID_ARGUMENT` |
| `MemoryAllocationFailed`, `OutOfResources`, `DelegateMemoryAllocationFailed` | `EF_OUT_OF_MEMORY` |
| `NotFound`, `AccessFailed` | `EF_NOT_FOUND` |
| `NotSupported`, `NotImplemented`, `OperatorMissing`, `DelegateInvalidCompatibility` | `EF_NOT_SUPPORTED` |
| everything else (incl. `InvalidProgram`, `InvalidExternalData`, `Internal`) | `EF_RUNTIME_ERROR` |

Failures are thrown as `error::StatusError(status, message)`; `error::boundary` catches it before
`std::exception` and returns that status with the message stored in the thread-local last-error slot.
Raw ET enums never cross the C boundary.

## Behaviour

- `method.execute()` must return `Error::Ok`; otherwise `StatusError(map_et_error(status), "ExecuTorch execute failed")`
- A failed run publishes nothing: the adapter throws before any output is returned, and the next run
  rebinds its input first (no stale `EValue` from the previous invocation)
- `warm()` runs one throwaway execution over a zero-filled input and is idempotent

## Acceptance criteria

- [x] Every table row reachable/validated (`map_et_error` unit checks + real ET error paths)
- [x] `Error::Ok` only for success; unknown errors → `EF_RUNTIME_ERROR`
- [x] No ET enum exposed through `ef_status_t` or any header
- [x] Exceptions never cross `extern "C"` (`boundary`, verified by A01 contract test + A09 C11 test)
- [x] No stale output after a failed or repeated execution

## Evidence

`EdgeFlowAdapterContractTest` (StatusError preservation, clean-call clearing), `EdgeFlowExecuTorchAdapterTest`
(rebind and repeat determinism), `EdgeFlowPredictorExecutorchAbiTest` (error statuses through the ABI).

## Limit

Synchronous only: no cancellation, deadline or worker queue (M4/M5).

**Next:** A07 — Output Extraction and Buffer Copy
