# W1 A06 — Benchmark Methodology

**State:** `done`

A number without a method is a rumour. The benchmark reports what it measured, how it aggregated, and
where its own numbers are weak.

## Method

| Decision | Choice |
|---|---|
| Warmup | 10 by default, configurable |
| Measured iterations | 100 by default, configurable |
| Phases timed separately | binding, execution, retrieval, copy, end-to-end |
| Percentiles | nearest-rank, `ceil(p*n)` |
| Stddev | population |
| Output | JSON, including memory and environment |

## Acceptance criteria

- [x] Warmup separated from measurement
- [x] Per-phase timings, so a regression is attributable
- [x] Percentile method stated in the output itself
- [x] Small-sample caveat printed: P99 from few samples is indicative, not tail evidence
- [x] Build type recorded, so Debug numbers cannot be mistaken for performance

## Evidence

A 50-iteration Debug run reports `execution_latency_ms.p50 = 105.356`, `mean = 105.494`, with
`percentile_method: nearest-rank; rank=ceil(p*n)` and the `p99_caveat` string present in the JSON.
Initialization phases and memory blocks are reported alongside.

## Limit

Debug build on one machine. The README states that Release must be used for performance comparisons and
that sanitizer timings must never be compared with Release timings.

**Next:** A07 — Lifecycle Stress
