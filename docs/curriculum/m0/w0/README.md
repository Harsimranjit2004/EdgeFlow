# W0 — Runtime Fundamentals

**State:** `done` · **Milestone:** M0 · **Assignments:** A01–A06

The workshop behind the vertical slice: what the runtime guarantees, how bytes are laid out, who owns
them, where the memory comes from, and how you prove the process tears down. It runs *before* the C ABI,
because every decision in W2 is downstream of one made here.

> Provenance: the W0 catalogue is this repository's own teaching split (proposed), not an upstream
> artifact. The evidence behind it is real: the native runner, the fixture manifests and the allocator
> experiments all pre-date the ABI work.

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Runtime Execution Contract](A01-runtime-execution-contract.md) | Program/Method lifecycle, what the runner must supply | `done` |
| A02 | [Tensor Wire Format](A02-tensor-wire-format.md) | dtype, shape, byte order, the model's contract | `done` |
| A03 | [Memory Planning and Arenas](A03-memory-planning-and-arenas.md) | arena vs hierarchical allocator, capacity vs peak | `done` (experimental) |
| A04 | [Ownership at the Runtime Seam](A04-ownership-at-the-runtime-seam.md) | borrowed input, owned output copy | `done` |
| A05 | [C ABI as a Linkage Exercise](A05-c-abi-linkage-exercise.md) | `extern "C"`, visibility, a calling C program | `done` |
| A06 | [Process Teardown and Lifecycle](A06-process-teardown-and-lifecycle.md) | fresh-process stress and what it does not prove | `done` |

## Why this ordering

A01 tells you what a "run" *is*. A02 fixes what crosses the boundary. A03 explains why a capacity is not
a peak and why the benchmark reports both. A04 decides who frees what — the rule A08 later froze into a
public contract. A05 proves a C program can call into the core at all. A06 proves the process can end.

## Exit criteria

- [x] One pinned runtime checkout, recorded by commit
- [x] The model's tensor contract written down and asserted by fixtures
- [x] Allocator behaviour measured, with capacity and peak-temporary documented as different things
- [x] Input borrowed / output owned stated once, before it became ABI law
- [x] A C program links and calls an EdgeFlow entry point
- [x] A fresh-process lifecycle stress exists, passes, and states its own limit
