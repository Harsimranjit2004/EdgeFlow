# ADR-0021 — M4 Sessions and Leases

**Status:** accepted · **Date:** 2026-12-22 · **Owner:** Harsimranjit Singh
**Extends:** ADR-0001 (ownership), ADR-0018 (M1 model records/leases), ADR-0019 (M2 trust), ADR-0020 (M3 adapter seam/resolver)

## Context

M3 gave one pinned model/runtime load per `ef_runtime_predictor_create`. M4 must compose M1 exact-version identity, M2 trust-checked resolution and M3's adapter lifecycle into owned loaded sessions: single-flight load by exact key, leases that pin exact versions and prevent close while in use, bounded pooling/concurrency, accounted resource reservations with pressure behavior, safe drain/close/quarantine, and conformance evidence. Host-only evidence cannot establish Android/iOS behavior.

## Decision

### M4-A01 Session state and single-flight load

* Additive C ABI `core/include/edgeflow/ef_session.h` (16 exports, inventory 79) plus one additive status code `EF_BUSY = 19`.
* Session states: `UNLOADED(1) -> LOADING(2) -> READY(3) -> DRAINING(4) -> CLOSED(5)`, plus `QUARANTINED(6)`. Failed load is terminal for that attempt: `CLOSED`, adapter/resources cleaned, pool entry removed; a later `ef_session_open` with the same key starts a fresh attempt (retryable by explicit reopen, never silently).
* Session key is canonical text hashed with SHA-256 over: model id, version, variant, manifest digest, artifact SHA-256/size, runtime id/version/build id, device/platform token, execution config token, precision and backend. Same key reuses/joins; any mismatch creates a distinct session subject to bounds. Key is never just model id.
* Single-flight: manager pool maps key digest to session; first caller becomes creator and runs load; concurrent same-key callers wait on the session's load condition and receive either the same READY session or the same structured failure/status/error (`single_flight_joins`, `load_failures` recorded); different keys are independent subject to `max_sessions`.
* Load verifies pinned resolution/record/artifact against the M1 registry, live capability snapshot against M3 resolution, reserves accounted bytes, validates/loads through the M3 provider adapter, compares runtime tensor contract with the pinned manifest contract, then publishes READY atomically after all checks. `close_requested` before publish aborts, cleans up and fails waiters with `EF_INVALID_STATE`.
* Activation changes cannot retarget a load: the resolved version/digest/artifact identity is pinned and revalidated; active-pointer generation is not consulted.
* Threading/locking: manager mutex protects pool/counters/shutdown/execution slots; session mutex protects state/leases/failures; session execution mutex serializes adapter calls and close; lock order is manager -> session where both are needed, execution -> session for execute/close, session -> governor; manager never holds its lock while calling session close/remove.

### M4-A02 Leases and exact version pinning

* Lease tokens are opaque registry tokens with unique session lease ids; `acquire` only in `READY`, rejects `DRAINING`/limit with `EF_BUSY`, non-ready with `EF_INVALID_STATE`, budget failure with `EF_QUOTA`. Acquire reserves/commits a pinned working-set ledger entry before incrementing active count.
* Active-use count increments before adapter code and decrements exactly once on every path; release is guarded by an atomic lease-active flag + token take (double/stale/foreign release returns `EF_INVALID_HANDLE`), sets active false before decrement, releases the pinned working-set entry, and finalizes close/resources only for `DRAINING`/`QUARANTINED` at zero active leases.
* Public execution (`ef_session_lease_execute`, `ef_session_execute`) validates the input descriptor/spec against the loaded contract, borrows input bytes (copied into EdgeFlow-owned buffer for the call), requires a global execution slot and takes the per-session execution mutex; output is an independently owned `ef_buf_t` usable after lease/session close. Outputs do not pin a session.
* `ef_session_execute` acquires an internal lease and releases it on every success/failure path. Reviewer trace: public execute -> handle token -> Session state/lease -> adapter `execute` -> owned `Buffer` -> `ef_buf_t`; release -> working-set entry release -> optional close finalization.
* Lease guarantees lifetime only; adapter calls remain serialized by the session execution mutex (M3 adapter is not thread-safe). Multiple leases are permitted up to `max_active_leases_per_session` for lifetime/working-set accounting but never execute concurrently on one adapter.

### M4-A03 Session pooling and concurrency limits

* Manager pool is bounded by `max_sessions` (1..64); pool full returns `EF_QUOTA` before load for a new key while same-key ready/loading reuse still works.
* `max_active_leases_per_session` (1..16) bounds active leases; `max_concurrent_executions` (1..256) is a global execution slot cap; absence of a slot returns `EF_BUSY` without calling the adapter. `max_active_executions_observed` is reported in stats.
* Pool key separation verified for model version, manifest digest, execution config and open options; sessions with active leases are never evicted by pressure; M5 owns global priority/deadline queues (not implemented here).

### M4-A04 Resource reservations and memory pressure

* Reuses the W5 `ResourceGovernor` ledger/budget/reservations. Manager config supplies `memory_budget_bytes`, `safety_reserve_bytes`, `model_residency_estimate_bytes`, `runtime_overhead_estimate_bytes`, `working_set_estimate_bytes`. Budget is built with configured + advisory signals and safety reserve; effective budget = configured − safety reserve.
* Ledger entries: model residency (`SharedWeights` category, per-session estimate, no sharing-key dedupe), runtime overhead (`RuntimeOverhead`), working set per active lease (`WorkingSetReservation`, pinned while active). All amounts are tagged `Estimated`; M1 content-addressed disk blobs are not treated as resident RAM, and EdgeFlow accounting bytes are explicitly not process RSS or GPU/NPU memory.
* Reservation happens before adapter validate/load or lease increment; commits produce stable resource ids released exactly once on failure/close/lease release. Load failure/cancellation/quarantine/close release only that operation's reservations and adapter.
* `ef_session_manager_apply_memory_pressure(percent)` monotonically tightens effective budget (1..100) and closes only idle READY sessions (zero leases, oldest last-used first) until accounted bytes fit where possible; leased/quarantined/loading sessions are protected even if over budget. Future admission above tightened budget fails `EF_QUOTA`. No OOM-prevention claim.

### M4-A05 Drain, close, cancellation and quarantine

* `ef_session_close` is idempotent: READY with zero leases closes immediately; READY with leases enters DRAINING, blocks new leases (`EF_BUSY`), allows existing leases to execute/release, and closes adapter exactly once when the last lease releases; LOADING sets `close_requested` so the loader cleans up before publish; QUARANTINED closes once idle.
* Automatic quarantine after `quarantine_failure_threshold` consecutive adapter execution failures (success resets counter); `ef_session_quarantine` allows explicit quarantine with bounded printable reason. Quarantine sets state QUARANTINED, blocks leases/execution, releases adapter/resources once active leases reach zero, keeps the session unavailable in state QUARANTINED until `ef_session_close`; recovery is close + reopen a fresh attempt. Late completions cannot resurrect a closed session (closed removed from pool; handles reference shared state only).
* `ef_session_manager_shutdown` rejects new opens and requests close on every session; returns `EF_OK` only when no session remains loading/draining/quarantined, else `EF_BUSY` while active leases finish and remove themselves. Destroy releases the manager token and best-effort requests close; sessions with active leases remain safe through lease/handle references.
* Cancellation is cooperative at operation boundaries only: queued work/scheduler cancellation is M5 out of scope; in-flight native kernel interruption is not claimed. Adapter close failure path: adapter close is idempotent; cleanup still releases EdgeFlow reservations and records closed state (no falsified reservation success).

### M4-A06 Concurrency and device conformance

* `tests/unit/test_session_manager.cpp`: deterministic fake M3 adapter barriers cover single-flight success/failure sharing, pool limits, close/drain with two leases, close during load/shutdown, quarantine/recovery, budget/pressure/pinned protection, global execution slot + per-session serialization, distinct versions, stale/failed cleanup.
* `tests/conformance/test_session_abi.c`: C11 public headers only with real ExecuTorch adapter: concurrent same-key open via pthreads, pool reuse, parallel lease/execute parity, two-lease drain/close/ownership, shutdown drain, explicit quarantine/recovery, pool/key separation, budget/pressure, M1 activation pin preservation v1/v2, stale/argument errors, provider-unavailable explicit.
* Gate `scripts/run_m4_session_gate.py`: requires all 8 M4_CASEs PASS, unit suite, full host ctest **55/55**, inventory **79/79**, header runtime-neutrality scan, privacy scan; evidence `docs/evidence/m4/{session-gate.json,m4-conformance.log}`.
* Matrix binds claims to host arm64 + ExecuTorch 1.5.0+985c1cec Debug + tinycnn v1/v2 fixtures. Physical Android/iOS, emulators/simulators, Release, sanitizer-instrumented archives, other models, OS memory equality/OOM prevention and M5 scheduler are **Unverified/not claimed**.

## Public ABI additions

`core/include/edgeflow/ef_session.h` adds 16 `EF_API` exports; `EF_BUSY = 19` additive status; no existing symbol/signature/struct layout changed; public headers remain runtime-neutral; frozen 21-function facade boundary untouched. `ResourceGovernor` gains internal `reservation_resource_id(token)` helper (not public ABI).

## Consequences / risks

* Accounting is estimates only; real RSS/GPU memory can exceed or differ from configured amounts.
* Multiple leases may exist on one session while adapter executions serialize; callers needing parallelism must open distinct keys/sessions (subject to pool/budget).
* Quarantined sessions remain in the pool (unavailable, resources released) until explicitly closed; opening the key returns EF_INVALID_STATE until then.
* Physical device and OS memory-pressure signal integration remain unverified; host pressure API is advisory.
* M5 scheduler/admission queues are intentionally absent; M4 provides stable session/lease contract for M5.

## Evidence / references

* Tests: `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest` (8 cases; TinyCNN parity max abs error `2.23517418e-08`).
* Gate: `python3 scripts/run_m4_session_gate.py`; evidence `docs/evidence/m4/`.
* Report/matrix: `docs/m4/session-gate-report.md`, `docs/m4/session-gate-matrix.md`.
* Curriculum: `docs/curriculum/m4/README.md` + A01–A06; milestone `M04-sessions-and-leases.md`.
