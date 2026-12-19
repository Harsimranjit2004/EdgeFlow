# A08 — Buffer Ownership

**State:** `done`

Someone must own the bytes. This assignment makes ownership explicit on both sides of the boundary:
caller-owned input is borrowed for the call, runtime output is copied into an EdgeFlow-owned buffer and
released by an explicit callback.

## Deliverables

| Piece | Path | What it does |
|---|---|---|
| Buffer object | ``core/src/buffer/buffer.h`, `buffer.cpp`` | `allocate` (zero-initialized, rejects size 0 and > `PTRDIFF_MAX`), `copy_from`, immutable `data()`, `mutable_data()` only via `BufferAccess` |
| Output owner | ``core/src/buffer/output_owner.h`, `output_owner.cpp`` | holds a `shared_ptr<Buffer>`; `edgeflow_buffer_output_release(void*)` is the C release hook |
| Buffer handles | ``core/src/api/handle_registry.cpp`` | `register_buffer` / `acquire_buffer` / `release_buffer` with the same token discipline as engines |
| Execution seam | ``core/src/adapter/execution_interface.h`` | `execute(const Buffer& input) -> shared_ptr<Buffer>` — borrowed in, owned out |
| Lifetime evidence | ``tests/unit/test_buffer.cpp`` | source mutation after copy does not affect the buffer; last reference releases; release callback frees |

## Acceptance criteria

- A borrowed input is never freed by EdgeFlow, and is never read after `execute` returns
- Output bytes are copied before the runtime scratch memory is reused, so results cannot be corrupted by the next inference
- Release is exactly-once: double release is a caller bug caught by the handle table, not a double free
- A zero-size or oversized allocation fails loudly instead of returning a short buffer

## Verification

Evidence today: `EdgeFlowBufferUnitTest` (allocation, copy independence, output release, concurrency),
`EdgeFlowBufferAbiTest` (the public C contract), and `ADR-0001-buffer-ownership-contract.md`.

```bash
cmake --build build
ctest --test-dir build -R EdgeFlow --output-on-failure
```

Closed. Both halves are now implemented and green; the commands above must stay green for it to remain
closed.

## Closure record

The internal `Buffer` / `OutputOwner` layer already satisfied the storage and lifetime criteria. The
public-ABI half — the part the upstream specification refuses to count as done because the C++ class
compiles — was closed by this work:

| Piece | Where |
|---|---|
| Ownership contract, 12 decisions incl. the ten §16 questions | `docs/decisions/ADR-0001-buffer-ownership-contract.md` |
| Public surface (`ef_buf_create` / `ef_buf_data` / `ef_buf_release`) | `core/include/edgeflow/ef_buf.h`, included by `edgeflow.h` |
| Implementation, all entry points through `error::boundary` | `core/src/api/c_api_buf.cpp` (registered in `core/CMakeLists.txt`) |
| Handle integration: create → `register_buffer`, view → `acquire_buffer`, release → `release_buffer` | `core/src/api/handle_registry.cpp` |
| Release-hook signature locked at compile time | `static_assert` in `core/src/buffer/output_owner.cpp` |
| C11 conformance: 22 cases (transactional failure, copy independence, untouched out-params, wrong-type handle, stale/double release, outliving the engine, `EF_OUT_OF_MEMORY`) | `tests/conformance/test_buffer_abi.c` → `EdgeFlowBufferAbiTest` |
| One-byte allocation, zero-length copy, concurrent allocate/release, concurrent immutable reads | `tests/unit/test_buffer.cpp` → `EdgeFlowBufferUnitTest` |

Validation, all four lanes, 14/14 tests: Debug (`build/`), Release (`build-release/`),
ASan+UBSan (`build-sanitize/`), TSan (`build-tsan/`). `nm -gU` on the shared library shows
`_ef_buf_create`, `_ef_buf_data`, `_ef_buf_release` and no other exported symbol.

Two limits worth remembering: the prebuilt ExecuTorch archives are not instrumented, and releasing a
buffer while another thread reads it is not a supported pattern — shared ownership keeps bytes alive, it
does not synchronize mutation.

## References

- `docs/reference/architecture/memory-ownership.md`
- `docs/reference/architecture/data-plane.md` §4

**Next:** A09 — Predictor Interface
