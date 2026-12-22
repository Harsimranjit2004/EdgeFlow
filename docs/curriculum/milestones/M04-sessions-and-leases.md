# M4 — Sessions and Leases

**State:** `done` on host/core + additive public C ABI (ADR-0021, 2026-12-22; physical Android/iOS session execution Unverified)

Session lifecycle, pooling, leases, cancellation and quarantine.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | Session Lifecycle |  | proposed |
| W2 | Session Registry |  | proposed |
| W3 | Single-flight Loading |  | proposed |
| W4 | Session Pooling |  | proposed |
| W5 | Lease and Reference Management |  | proposed |
| W6 | Resource Eviction |  | proposed |

## What this milestone must contain

- `max_sessions` is a hard bound enforced by admission, not a hint
- Concurrent warm of one model loads one instance (single-flight)
- A session that fails twice is quarantined instead of retried forever

## Exit criteria

- Pool exhaustion returns `POOL_EXHAUSTED` within the deadline
- Stale leases are detectable and produce `STALE_VERSION`, not corruption
- Eviction never frees memory a run is still reading

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root

## Implemented package (2026-12-22)

* Public header: `core/include/edgeflow/ef_session.h` (16 additive exports; total 79) plus additive status `EF_BUSY = 19`.
* Core: `core/src/session/session_manager.{h,cpp}`, `session_tokens.{h,cpp}`; public wrappers: `core/src/api/c_api_session.cpp`; resource ledger reuse via `core/src/resource/` (`reservation_resource_id` helper).
* Decision record: `docs/decisions/ADR-0021-m4-sessions-leases.md`.
* Assignment docs: [docs/curriculum/m4/README.md](../m4/README.md) (A01–A06).
* Tests/gate: `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest` (8 cases), `scripts/run_m4_session_gate.py`; full host `ctest` 55/55; evidence `docs/evidence/m4/`.
* Gate report/matrix: `docs/m4/session-gate-report.md`, `docs/m4/session-gate-matrix.md`.
* Explicit scope notes: host arm64 only; mobile/emulator/Release/sanitizer lanes Unverified; accounting estimates are not OS/GPU memory guarantees; M5 scheduler out of scope; quarantine requires close+reopen for fresh attempt.
