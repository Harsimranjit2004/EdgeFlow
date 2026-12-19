# W0 A04 — Ownership at the Runtime Seam

**State:** `done`

The runtime owns its input and output memory. The caller owns its bytes. Between them, exactly two rules
are possible — borrow, or copy — and this assignment picks one per direction.

## The rule

| Direction | Rule | Why |
|---|---|---|
| Input | **borrowed** for the duration of the call | the caller's buffer is valid; copying it again would be waste |
| Output | **copied** into caller-owned storage | the runtime reuses its output memory on the next run, so a borrowed view would go stale |

## Acceptance criteria

- [x] Borrowed input is never freed by the library
- [x] Output bytes are copied before the runtime's memory can be reused
- [x] A test proves the output survives reuse of the source (mutate the source, re-read the result)
- [x] The rule is written down before it became a public ABI promise

## Evidence

`experiments/buffer_ownership/main.cpp` prototypes the borrow/own split. It became real in A08:
`Buffer::copy_from`, `OutputOwner` and `edgeflow_buffer_output_release`, with
`EdgeFlowBufferUnitTest` asserting that a mutated source does not change the retained output and that the
release callback frees exactly once.

## Limit

A08 added a public buffer API and a caller-facing release path; the experiment only sketched it.

**Next:** A05 — C ABI as a Linkage Exercise
