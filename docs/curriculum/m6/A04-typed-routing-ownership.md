# M6-A04 — Typed Routing and Intermediate Ownership

**Status:** done (host/core; ADR-0023) · **Tests:** `EdgeFlowPipelineUnitTest`, `EdgeFlowPipelineAbiTest`

## Implemented
- `GraphValue` = EdgeFlow-owned `Buffer` + typed contract `{dtype, rank, dims, byte_length, contract digest}`; runtime pointers/native memory never escape adapters. Compile enforces exact destination port dtype/shape; no implicit runtime conversion (conversion requires an explicit allowlisted op).
- Fan-out: `ValueRouter` publishes node output with consumer reference count (one per DATA/CONDITION consumer edge), values shared via internal immutable EdgeFlow buffers; source remains available while any consumer pending; consumer release decrements exactly once; duplicate/underflow release rejected; destroyed when last consumer released unless terminal-retained.
- Fan-in: AGGREGATE `sum` iterates declared input port order, independent of completion order (tested with swapped branch completion scripts yielding identical output); missing skipped inputs tolerated only under `allow_skipped`; failed inputs propagate skip/failure; aggregate with no present inputs becomes skipped.
- Ownership/lifetime: model and op output buffers stay alive through dependent consumers; terminal output refs retained on publication, transferred exactly once via `take_terminal` to `ef_buf_t*`; internal cleanup (`release_all`/run end) never frees caller-owned output; double take returns null; output remains valid after plan/scheduler/session teardown until caller `ef_buf_release`.
- Bounded intermediates: run options `max_live_intermediate_bytes` (default 64 MiB) and `max_live_values` (default 128); publish over budget returns `EF_QUOTA` -> node failed with `intermediate_budget`; router unit test verifies rejection leaves accounting intact and release_all zeroes live counts.
- Ownership transitions observed in unit tests under parallel completion/cancellation; output digests recorded for privacy-safe evidence.

## Evidence / acceptance
- Unit: router fanout release ordering/retained output/double release/budget; chain output digest; fanout+merge output determinism; all run outputs survive teardown; intermediate live bounds.
- C11: conditional merge output buffer owned by caller after teardown; real TinyCNN model output -> op output ownership transferred to caller.
