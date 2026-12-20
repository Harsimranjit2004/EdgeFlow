# W8 A04 — Failure, Resource and Lifecycle Gate

**State:** `done`

Exercise integration failure paths, reservation/ownership cleanup, shutdown and repeated runs to
confirm components compose safely.

## Deliverables

- `docs/m0/failure-resource-gate.md` — 17-row scenario matrix (model validation, compatibility
  rejection, admission/budget, runtime load failure, input binding, execution, output allocation,
  cancellation/close, double release, pinned/in-flight eviction, concurrency, repeated in-process and
  fresh-process lifecycle, teardown, mobile bridge failures, app background/foreground) mapped to
  executing tests and evidence.
- `docs/evidence/w8/sanitizer-core-lane.log` — `build-sanitize` (ASan+UBSan) core lane **31/31**.

## Acceptance criteria

- [x] Scenario matrix covers every acquisition/failure boundary
- [x] For each row: handles, reservations, buffers, output visibility, status and cleanup owner recorded
- [x] Forced failures unwind partial initialization; no result published (corrupt model, malformed input, missing model)
- [x] Concurrent reserve/release and pinned/in-flight eviction covered (`EdgeFlowResourceConcurrencyTest`, governor/budget tests)
- [x] Repeated lifecycle in-process (100 cycles with active counters) and fresh-process smoke (`NativeLifecycleSmoke`) recorded
- [x] Sanitizer configuration run on host core code; prebuilt ExecuTorch archives uninstrumented noted as a coverage limit
- [x] Mobile teardown behaviour limited to tested bridge semantics (`close()` idempotent, safe post-close rejection, 25 cycles); OS background/pressure paths **Unverified**
- [x] No unbounded growth observed in defined counters; RSS limitations stated
