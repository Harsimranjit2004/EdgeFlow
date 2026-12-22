# M10-A06 — Soak, Backpressure, and Device Conformance
**Status:** host arm64 Pass; physical device/camera/native-buffer/zero-copy/thermal **Unverified/out of scope** (ADR-0027)
**Evidence:** `scripts/run_m10_stream_gate.py` -> `docs/evidence/m10/`; report/matrix `docs/m10/`.
- Unit: 5000-op latest-only soak bounded high-water exact drop accounting, SPSC wraparound, MPSC thread-safety, blocking producer/gap/payload ownership, controls `double_release`, `blocking_policy_without_capability`, `queue_over_capacity` detected.
- C11 conformance: 3/3 cases (packet/clock/GAP/EOS/schema, bounded rings/overflow/ownership, real M6 plan via M5 scheduler continuous bounded output); metrics processor packets 2, outputs dropped 1, bounded high-water ≤1; host `ctest` 67/67; ABI 151/151; neutral headers; privacy scan; clean revision.
- Physical Android/iOS camera/provider/permission/native buffer (CVPixelBuffer/AHardwareBuffer/IOSurface) behavior, zero-copy mapping/copy costs, device FPS/thermal/pressure soak, background/rotation callbacks, M11 reference workload and M14 facade remain Unverified/out of scope; host copies payload bytes and makes no zero-copy claim.
