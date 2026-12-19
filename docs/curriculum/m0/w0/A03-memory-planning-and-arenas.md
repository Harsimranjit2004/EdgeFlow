# W0 A03 — Memory Planning and Arenas

**State:** `done (experimental)`

Where does a run's memory come from, and what does "capacity" mean? The answer shapes both the benchmark
reporting and the later session/pool design (M4).

## What was built and compared

| Experiment | What it demonstrates |
|---|---|
| `experiments/executorch_allocator.cpp` | driving the runtime's planned arena directly |
| `experiments/arena_allocator.cpp` | a bump arena: one allocation, no per-tensor frees |
| `experiments/hierarchical_allocator.cpp` | sized buckets for steady-state reuse |
| `experiments/tensor_evalue.cpp` | how a tensor value reaches the runtime's input slot |

## Acceptance criteria

- [x] Arena vs hierarchical behaviour is measured, not asserted
- [x] The benchmark separates **configured capacity** from **temporary usage after execution**
- [x] The report states plainly that temporary usage measured after execution is not peak
- [x] RSS is reported as an OS-level snapshot, never as proof of allocation

## Evidence

`benchmark.json` carries a `memory` block (arena capacity/usage, application-owned buffer sizes) and a
`process_memory` block (RSS snapshots). The README's benchmark section states the caveat: "Temporary
allocator usage is measured after execution and is not peak temporary usage. Explicit arena capacities
are not total process memory."

## Limit

These are experiments — they informed the design but are not part of the shipped library. Nothing in
`core/` depends on them yet; M4's pooling work is their real consumer.

**Next:** A04 — Ownership at the Runtime Seam
