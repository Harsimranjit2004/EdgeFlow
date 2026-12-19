# W0 A05 — C ABI as a Linkage Exercise

**State:** `done`

Before designing 21 exports, prove that one C program can call one C++ implementation through a header
that contains no C++.

## What the exercise does

| Piece | Path |
|---|---|
| C++ implementation with `extern "C"` | `experiments/c_abi/calculator.cpp` |
| C-compatible header with `#ifdef __cplusplus` guards | `experiments/c_abi/calculator.h` |
| C consumer, compiled as C | `experiments/c_abi/main.c` |

It is built by the normal CMake configure, so the linkage is exercised on every build, not just once.

## Acceptance criteria

- [x] A C translation unit includes the header and links the C++ object
- [x] `extern "C"` is applied to the definition, not hoped for from the header
- [x] Symbol visibility is a build property, so only the marked symbols escape
- [x] The pattern is copyable: every later export follows it

## Evidence

`experiments/c_abi/CMakeLists.txt` builds the pair in the default configure; the same shape appears in
`core/src/api/c_api.cpp` with `EF_API` and `extern "C"` on every definition (A01/A02).

## Limit

The calculator is a linkage demo, not a design. The real visibility rule lives in
`core/CMakeLists.txt` (`CXX_VISIBILITY_PRESET hidden`) and is audited with `nm -gU`.

**Next:** A06 — Process Teardown and Lifecycle
