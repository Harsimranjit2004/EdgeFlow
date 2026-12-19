# W1 — First Inference Pipeline

**State:** `done` · **Milestone:** M0 · **Assignments:** A01–A08

W0 explained the runtime. W1 makes one real model run end to end and proves the result numerically — the
part of M0 that exists whether or not an ABI ever ships.

> Provenance: the W1 catalogue is this repository's own teaching split (proposed). Every artifact below
> pre-dates the ABI work and is wired into CTest.

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Deterministic Export](A01-deterministic-export.md) | seeded TinyCNN, eval mode, no training state | `done` |
| A02 | [Fixtures and Reproducibility](A02-fixtures-and-reproducibility.md) | hashes, framework version, pinned pairs | `done` |
| A03 | [Native Runner](A03-native-runner.md) | load → bind → execute → retrieve | `done` |
| A04 | [Numerical Parity](A04-numerical-parity.md) | atol/rtol, per-element comparison, diagnostics | `done` |
| A05 | [Negative Input Binding](A05-negative-input-binding.md) | malformed input is rejected, no artifact written | `done` |
| A06 | [Benchmark Methodology](A06-benchmark-methodology.md) | warmup, phases, nearest-rank percentiles | `done` |
| A07 | [Lifecycle Stress](A07-lifecycle-stress.md) | fresh-process cycles under CTest | `done` |
| A08 | [Native Sanitizer Lane](A08-native-sanitizer-lane.md) | instrumented build, honest scope | `done` |

## Exit criteria

- [x] A seeded export produces the same model every time
- [x] Fixtures are pinned by hash and regenerate only on a match
- [x] The runner reproduces the reference output within atol 1e-5 / rtol 1e-4 on every pair
- [x] Malformed input is rejected without writing a partial artifact
- [x] Timing reports per-phase costs and labels percentiles by method and sample-size caveat
- [x] All of the above runs in `ctest`, not by hand
