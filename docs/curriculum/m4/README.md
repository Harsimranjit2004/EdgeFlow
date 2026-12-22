# M4 — Sessions and Leases (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0021; physical
Android/iOS session execution **Unverified** — host arm64 only). **Branch:**
merged to `main` (formerly `m4-sessions-leases`).

M4 composes M1 exact model identity, M2 trust/integrity resolution and M3's
internal adapter seam into owned loaded sessions with leases, pooling,
accounted reservations, drain/close/quarantine and conformance evidence.

| Assignment | Page | Result |
|---|---|---|
| A01 Session State and Single-Flight Load | [A01](A01-session-state-single-flight.md) | Keyed session states, single-flight load, failure cleanup |
| A02 Leases and Exact Version Pinning | [A02](A02-leases-version-pinning.md) | Opaque lease tokens, balanced acquire/release, exact pin |
| A03 Session Pooling and Concurrency Limits | [A03](A03-pooling-concurrency.md) | Pool bounds, key separation, serialized adapter execution, global slot |
| A04 Resource Reservations and Memory Pressure | [A04](A04-reservations-memory-pressure.md) | W5 governor ledger/budget, EF_QUOTA, advisory pressure + idle eviction |
| A05 Drain, Close, Cancellation, Quarantine | [A05](A05-drain-close-cancel-quarantine.md) | Two-lease drain, shutdown, explicit/automatic quarantine, recovery |
| A06 Concurrency and Device Conformance | [A06](A06-conformance-device.md) | Unit + C11 conformance, gate, report/matrix |

Additive public ABI: `core/include/edgeflow/ef_session.h` (16 exports; inventory
79) and additive status `EF_BUSY = 19`. No ExecuTorch type in public headers.
Accounting bytes are EdgeFlow estimates, not OS RSS/GPU memory guarantees.
Unverified/not claimed: physical Android/iOS, emulators/simulators, Release and
sanitizer runtime archives, other models, OS memory equality/OOM prevention, M5
scheduler. Evidence: `docs/evidence/m4/`; report/matrix: `docs/m4/`.
