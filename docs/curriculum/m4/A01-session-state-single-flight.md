# M4-A01 — Session State and Single-Flight Load

**Status:** done (host/core; ADR-0021) · **Tests:** `EdgeFlowSessionManagerUnitTest`, `EdgeFlowSessionAbiTest`

## Implemented
- States: `UNLOADED(1) -> LOADING(2) -> READY(3) -> DRAINING(4) -> CLOSED(5)` plus `QUARANTINED(6)`. Failed load is terminal for that attempt (`CLOSED`, resources cleaned, pool entry removed); explicit reopen is retryable with a new attempt id.
- Canonical session key (`ef_session_key_t` + `key_digest`): model id/version/variant, manifest digest, artifact SHA-256/size, runtime id/version/build id, device platform token, execution config token, precision, backend. Never keyed by model id alone; any mismatch yields a distinct session.
- Single-flight: manager pool maps key digest to one session; concurrent same-key callers join the in-flight load and receive the same READY session or the same structured failure/status/error. Distinct keys load independently subject to `max_sessions`.
- Load order: validate pinned resolution, verify M1 record/artifact/state/digest, check live capability snapshot, reserve accounted bytes before native work, validate+load through the M3 provider adapter, verify runtime tensor contracts against the manifest, publish READY atomically. `close_requested` before publish aborts and cleans up exactly once.
- Activation pointer changes never retarget a load: exact resolved version/digest/artifact identity is revalidated; active-pointer generation is irrelevant.
- Lock/owner matrix documented in ADR-0021: manager mutex for pool/policy, session mutex for state/leases, execution mutex serializes adapter/close, governor mutex owns ledger; no session mutex held while taking manager lock.

## Evidence / acceptance
- Unit fake-adapter barriers: same-key concurrent success shares one adapter load and one attempt; same-key concurrent failure returns identical status/error to both waiters, releases reservations, removes pool entry, and supports a later fresh attempt; close/shutdown during load cancels and cleans up once.
- C11 conformance: pthread concurrent same-key open stats load_attempts==1, pool_hits + single_flight_joins == 1, same key_digest/load_attempt; pool hits on repeated open; stale digest resolution -> EF_STALE before resources; invalid options -> EF_INVALID_ARGUMENT.
