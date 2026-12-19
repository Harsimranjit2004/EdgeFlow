# W1 A03 — Native Runner

**State:** `done`

One executable that does the whole job: load a model, bind an input, run, retrieve, write.

## Shape

```
edgeflow_low_level <model.pte> <input.f32> <output.f32>
```

with opt-in flags for benchmarking and for the negative-input matrix. Load happens once; the same
`Program`/`Method` serves every iteration.

## Acceptance criteria

- [x] Load-once / run-many, with rebinding between iterations
- [x] Output is written as raw Float32 (40 bytes for `[1,10]`)
- [x] The runner validates the TinyCNN input contract instead of assuming it
- [x] Failure to load, bind or execute produces a non-zero exit and a message

## Evidence

`examples/native/low_level_runner.cpp` implements it; the default suite runs it 5 times over the fixture
pairs (`TinyCNNNumericalParity`), once through the negative matrix, and once in the lifecycle smoke. A
benchmark run prints `Actual inference output written: 40 bytes`.

## Limit

The runner is M0-shaped: one model, one method, one input, one output. Multi-model orchestration is M6+.

**Next:** A04 — Numerical Parity
