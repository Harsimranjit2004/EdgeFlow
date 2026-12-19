# A03 — Status and Error Handling

**State:** `done`

A C ABI cannot throw. Failures are values: a transport-class status, plus a human-readable message
for the caller's last failure on this thread.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Status enum | ``core/include/edgeflow/ef_status.h`` | 12 codes: `EF_OK` … `EF_INTERNAL_ERROR`, with `EF_ERROR_*` aliases kept for older callers |
| Thread-local message | ``core/src/error/error.cpp`` | `thread_local char last_error[512]`, copied with a bounded loop, never allocated |
| Error setters | ``core/src/error/error.h`` | `set`, `clear`, `message`, `status_string` — all `noexcept` |
| Exception boundary | ``core/src/error/exception_boundary.h`` | `bad_alloc` → `EF_OUT_OF_MEMORY`, `invalid_argument` → `EF_INVALID_ARGUMENT`, other → `EF_INTERNAL_ERROR`, `...` → unknown |
| Successful-call hygiene | ``c_api.cpp`` | `boundary` clears the message on entry, so a successful call leaves an empty message |

## Acceptance criteria

- A message set on one thread is invisible to another (tested with two threads)
- A 10,000-character message truncates at 511 bytes plus NUL, never overflows
- An unknown numeric status returns `"Unknown status"` instead of indexing out of bounds
- Every public function that can fail is wrapped in `error::boundary`

## Verification

Evidence today: `EdgeFlowErrorUnitTest`, `EdgeFlowPublicHeaderTest`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

This assignment is closed. The commands above must stay green for it to remain closed.

## References

- `docs/reference/architecture/api-design.md` §3 (error taxonomy)

**Next:** A04 — HandleTable
