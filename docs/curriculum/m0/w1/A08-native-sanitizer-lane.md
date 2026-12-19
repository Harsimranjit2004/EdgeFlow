# W1 A08 — Native Sanitizer Lane

**State:** `done`

Memory errors in native code do not announce themselves. The lane exists to make them announce themselves
during tests — with a scope stated up front.

## The lane

```bash
cmake -S . -B build-sanitize -DEDGEFLOW_ENABLE_SANITIZERS=ON
cmake --build build-sanitize && ctest --test-dir build-sanitize -R EdgeFlow
```

ASan + UBSan, a separate build directory, never mixed with the normal one.

## Acceptance criteria

- [x] One option per lane, no ad-hoc flags scattered in sources
- [x] Sanitizer build is its own directory, so flags cannot leak into a release build
- [x] The lane is run with the same tests as the normal build
- [x] The documented scope admits what is **not** instrumented

## Evidence

`build-sanitize` passes 21/21 (the full `-R EdgeFlow` set). The prebuilt ExecuTorch static archives are
not instrumented, and the README says so: leak results depend on platform toolchain, and "library
instrumented, prebuilt dependencies not" is the correct claim.

## Limit

ASan and UBSan are one lane; TSan is a separate build (`EDGEFLOW_ENABLE_TSAN`) because they cannot coexist.
The native runner's own execution path is only partially covered by instrumented code.

**Next:** W2 — Public C ABI
