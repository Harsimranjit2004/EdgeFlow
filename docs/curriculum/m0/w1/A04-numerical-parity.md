# W1 A04 — Numerical Parity

**State:** `done`

"The output looks right" is not evidence. Parity is a per-element inequality with declared tolerances.

## The rule

```
abs(actual - expected) <= atol + rtol * abs(expected)
```

with `atol = 1e-5`, `rtol = 1e-4`, applied to **every** element, over every fixture pair.

## Acceptance criteria

- [x] Per-element comparison, not an average
- [x] Tolerances are explicit CLI parameters with defaults, not hidden constants
- [x] The checker reports max/mean absolute error, RMSE and relative-error diagnostics
- [x] A non-zero exit on any failure, so CTest sees it
- [x] Invalid files fail loudly rather than producing a vacuous pass

## Evidence

`TinyCNNNumericalParity` reports **5 passed, 0 failed** across the fixture pairs.
`scripts/verify_numerical_parity.py` is the checker; `scripts/run_native_parity_suite.py` drives it.

## Limit

Passing parity means "this build reproduces this reference on this machine". It does not mean the runtime
is correct in general, and it does not cover operators the TinyCNN does not use.

**Next:** A05 — Negative Input Binding
