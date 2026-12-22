# M9 — Reliability and Adaptive Behavior (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0026; physical device
thermal/pressure validation **Unverified** — host arm64 with fixture signal
snapshots only). **Branch:** merged to `main` (formerly `m9-reliability-adaptive`).

M9 adds failure taxonomy/recovery ownership, bounded deterministic retries and
scoped circuit breakers, explicit approved fallback/degradation ladder with
recovery dwell, pure adaptive policy with hysteresis/unknown-signal
conservatism, and privacy-safe telemetry publication.

| Assignment | Page | Result |
|---|---|---|
| A01 Failure Taxonomy and Recovery Matrix | [A01](A01-failure-taxonomy-recovery-matrix.md) | 13 classes, 14 boundaries, idempotency/owners/hints, unknown-safe, fatal surfaced |
| A02 Bounded Retries, Circuit Breakers, Quarantine | [A02](A02-bounded-retries-breakers-quarantine.md) | Attempt/deadline/cancel/backoff bounds, scoped closed/open/half-open breaker, M4 quarantine owner |
| A03 Explicit Fallback and Degradation Ladder | [A03](A03-explicit-fallback-degradation.md) | Ordered declared ladder, policy gates, unknown/incompatible reject, recovery dwell |
| A04 Adaptive Signals and Hysteresis | [A04](A04-adaptive-signals-hysteresis.md) | Pure snapshot policy, dwell/no-flap, unknown/stale/conflict conservative, owner proposal |
| A05 Deterministic Replay and Reliability Gate | [A05](A05-deterministic-replay-gate.md) | Unit + C11 replay hash, 5 negative controls, M7 publication, gate/evidence |

Additive public ABI: `core/include/edgeflow/ef_reliability.h` (12 exports;
inventory 133). `ctest` 65/65. Physical device thermal/pressure, release/
sanitizer/large-model, real platform providers, M10 streaming, M14 facade and
in-process crash recovery remain Unverified/out of scope.
