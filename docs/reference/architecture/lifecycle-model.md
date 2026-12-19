# lifecycle-model.md — every state machine, and who may move it

Status: **PROPOSED**. Nine state machines, each owned by exactly one component. The value of putting them
in one document is §6: the *interactions* between machines are where this class of SDK actually breaks —
activation during a run, close during a load, quarantine after a fault, eviction next to a lease.

---

## 1. Engine (C0)

```
CREATED ──engine_start──► STARTING ──all components up──► READY ──engine_close──► DRAINING ──► STOPPED
                              │                                                              ▲
                              └──────────── construct failure ──► FAILED ────────────────────┘
```

| Transition | Guard | Side effect |
|---|---|---|
| CREATED → STARTING | no I/O performed yet | construct C1…C12 in dependency order |
| STARTING → READY | registry repair scan complete, host vtable validated | accept `ef_*` calls |
| READY → DRAINING | `ef_engine_destroy` | stop accepting new runs; drain in order C9 → C8 → C7 → C5 → C1 |
| DRAINING → STOPPED | all runs terminal, all leases released, all threads joined | free pools, close DB, flush nothing (telemetry already bounded) |

`ef_engine_create` is ≤ 1 ms and does no I/O. The repair scan happens on `engine_start`, which is
allowed to be slow and is called from a background thread by the binding.

---

## 2. Artifact version (C1)

```
DISCOVERED → RESOLVING → DOWNLOADING → VERIFIED → STAGED → INSTALLED → ACTIVE ⇄ SUPERSEDED
     │            │            │            │                              │
     │            │            └─► ABORTED ─┘                              └─► EVICTED
     │            └─► FAILED (missing dep, offline)         FAILED (terminal)
```

| From | To | Guard | Side effect |
|---|---|---|---|
| DOWNLOADING | VERIFIED | every chunk + whole-file digest match | blob rename + dir fsync, then rows |
| VERIFIED | STAGED | compatibility predicate passes | `version_files` committed |
| STAGED | INSTALLED | atomic publish (single transaction) | `installed_at` set |
| INSTALLED | ACTIVE | activation in `BEGIN IMMEDIATE` | generation bumped, audit row |
| ACTIVE | SUPERSEDED | another version activated in the same scope | previous pointer set |
| SUPERSEDED | ACTIVE | authorised rollback (epoch, signature, window, compat) | epoch advanced |
| SUPERSEDED | EVICTED | no lease, not `previous_version_id`, not pinned, not a dep of a pinned version | blobs unlinked only when unreferenced |

Every transition is `UPDATE … WHERE version_id=? AND state=?`, so a duplicate is a no-op, not corruption.
`FAILED` is terminal and keeps the manifest for diagnostics.

---

## 3. Instance slot (C5)

```
(absent) ─acquire→ CREATED ──load→ WARMING ──ok→ READY ⇄ BUSY ──release(leases==0)→ READY
                      │              │fail        │  │
                      │              ▼            │  └─version advanced / close / pressure→ DRAINING
                      │           FAILED          │                                        │
                      │        (no slot kept)     └─fault/cancel→ QUARANTINED ──close→ CLOSED
                      └──────────────────────────────────────────────────────────────────────┘
```

Invariants (each is a test in the prototype):

- **I1** a slot is handed out only if `state == READY ∧ version == artifact.current`.
- **I2** `adapter.close()` is called exactly once per instance, only at `leases == 0`.
- **I3** no slot exists for a failed load.
- **I4** a `QUARANTINED` instance is never leased again, even if the runtime looks healthy.
- **I5** manager `close()` is idempotent and makes `acquire()` raise.
- **I6** `leases` never goes negative; a double `release()` is a no-op.

**Why `WARMING` is a distinct state**: native loads take 10 ms–2 s and must not block other keys. Loads
run outside the slot lock; concurrent acquirers join one load (single-flight), and a failure wakes all
waiters with the *same* classified error instead of triggering a reload storm.

**Why `QUARANTINED` exists**: no runtime in scope offers a hard cancel, and a fault during `Invoke` can
leave a tensor arena half-written. A timed-out or faulted instance is not reusable; the state makes that
explicit rather than a comment.

---

## 4. Lease (C5)

```
GRANTED ──release──► RELEASED
   │
   └──version advanced under the lease──► STALE (the run fails closed at invoke entry)
```

- A lease is scoped, non-copyable, and holds no buffers — it is a pin on a version, not a session object.
- `StaleLease` is raised **at invoke entry**, not after: letting a stale run finish mixes model versions
  inside one pipeline result, which is a silent correctness bug rather than a visible failure (M04 open
  question 4's current answer).
- `force_close_after` (default 5 s) escalates a leaked lease to a forced close with `Poisoned` on the
  surviving leases; a leak must not pin memory forever.

---

## 5. Predictor, plan, run, task, stream

### 5.1 Predictor (C6)

```
REGISTERED ──schema resolved + providers validated──► READY ──artifact advanced──► STALE ──re-resolve──► READY
```

Construction is where failure belongs: unknown provider name → `ConfigurationError`; unavailable schema
→ `SchemaUnavailable`. `STALE` is not an error — it means the next `predict` re-resolves the schema at the
new version (or fails, if a provider name disappeared — loudly, because that is a real configuration
break).

### 5.2 Compiled plan (C8)

Immutable by construction: `COMPILED` is the only state. A graph change is a new plan with a new content
hash; hot-swapping a node in a running graph is **not supported** (`modules/06-pipeline-engine/DESIGN.md`
§8.3). Replacement happens at a run boundary.

### 5.3 Run and task (C7, C8)

```
run:   CREATED → RUNNING → { OK | FAILED | CANCELLED | EXPIRED }
task:  QUEUED → ADMITTED → RUNNING → { DONE | FAILED | CANCELLED | EXPIRED }
                 │
                 └─ deadline passed while QUEUED ─► EXPIRED (never dispatched)
```

| Transition | Guard | Note |
|---|---|---|
| QUEUED → ADMITTED | reservation token valid, deadline feasible, class queue not full | head-of-line bypass: the dispatcher scans past a task that cannot fit |
| ADMITTED → RUNNING | lease acquired | a lease failure returns the task to FAILED with the lease's code |
| RUNNING → DONE | adapter returned and output validated | release lease here, not later |
| any → CANCELLED | token observed at a queue wait or op entry | in-flight compute is not interrupted |
| run → OK | all sinks complete | partial policy applied at assembly |

**Run cancellation ordering is fixed**: (1) set token, (2) wake queue waiters, (3) signal ops that
support `cancel()`, (4) drop in-flight outputs by generation, (5) resolve `CANCELLED` only after every
worker task for that generation is observed complete. Step 5 is what prevents "cancelled" runs from
still writing into a buffer the app has reused.

### 5.4 Stream (C9, optional extension per ADR-0001)

```
CREATED ─open→ STARTING ─all nodes open→ RUNNING ⇄ PAUSED
                                            │  │
                          EOS from all producers │ cancel/error
                                            ▼  ▼
                                         DRAINING ─queues empty→ STOPPED
                                            └──────────────► FAILED
```

- `PAUSED` does not block producers: edges keep their policy, drops continue and counters increase.
- `DRAINING`: producers closed, in-flight packets still processed, nothing new accepted.
- `STOPPED` requires all worker tasks for the generation complete **and** every buffer returned
  (refcount check); a live buffer → `FAILED(LEAK)` in debug builds.

---

## 6. Interactions between machines (the part that matters)

| Event | Effect on other machines | Rule |
|---|---|---|
| **Activation** while a run is in flight | the run's lease pins its version; the pointer moves; the *next* `acquire` gets the new version | activation never invalidates a live lease; a session/predictor must not silently mix versions |
| **Close(drain=true)** during a run | instance → `DRAINING`; close deferred to last release; `force_close_after` escalates | an internal instance close may wait for an in-flight op only when `drain=true` **and** never on `T-UI` |
| **Cancel** mid-run | token set; instance → `QUARANTINED`; run → `CANCELLED` after tasks observed | cancel is ownership transfer, not interruption |
| **Quarantine** | slot removed from the table; the next acquire does exactly one fresh load | a quarantined instance is never reused, even if `instance_healthy()` would now say yes |
| **Idle eviction** | only `READY ∧ leases==0 ∧ not hot ∧ TTL expired`; never a slot with a waiter | eviction never blocks an acquire |
| **Pressure (L2+)** | governor returns an eviction list; the caller closes instances; caches drop compiled artifacts first | memory pressure never kills a leased instance — the budget arithmetic assumes it cannot |
| **Engine drain** | C9 stops producers first, then C8 plans, then C7 tasks, then C5 leases, then C1 blobs | the reverse order of construction, so no component is destroyed while a lower one holds a pointer to it |
| **Model rollback** | same as activation, plus a contract re-check against the *current* gate | a rollback cannot reintroduce a contract the app no longer supports |
| **Predictor stale** | the next `predict` re-resolves; a warm schema cache entry for the old version is retained (rollback may need it) but never served for the new one | schema cache is keyed by artifact version, not by predictor |

### 6.1 Illegal transitions (rejected by construction, not by convention)

- `INSTALLED → ACTIVE` without a compat verdict → refused (the gate is the only way in).
- `READY → BUSY` with `version != current` → refused (I1).
- `QUARANTINED → READY` → impossible; the slot is gone.
- `RUNNING → PAUSED` for a stream node mid-frame → not offered: stream nodes are non-preemptible once
  started.
- `COMPILED plan` mutation → impossible; plans are immutable values.
- `STOPPED → RUNNING` for an engine → create a new engine (a stopped engine holds no resources and no
  guarantees).

---

## 7. Timeouts, and what "no timeout" means here

| Operation | Default | Rationale |
|---|---|---|
| start call (`predict` / `pipeline.run`) | none (deadline is per-call, supplied by the caller) | a default timeout turns slow-but-correct devices into failures |
| interactive run | caller-supplied; typically one frame | the caller knows its frame budget, the SDK does not |
| `acquire` | `acquire_timeout` (policy, default ~0.4 s in the prototype) | bounded pool must fail predictably rather than thrash |
| load | bounded by the run's deadline; no separate load timeout | a load that outlives its reason to exist should fail with the run |
| stream node | `ts + budget_ms` | freshness is the SLO, not completion |
| engine drain | `force_close_after` (5 s) | leaked leases must not pin memory forever |

**No timeout is indistinguishable from an infinite timeout in the API** — both mean "the caller
decides". The SDK never invents one silently; every enforced timeout is a configurable policy value with
a documented default.

---

## 8. Lifecycle test obligations (what must be provable before shipping)

| Obligation | Evidence today |
|---|---|
| crash at any install step is recoverable, never activatable | registry prototype: 11/11, real `os._exit` kills |
| no reader sees a partial manifest during activation | prototype: 12 upgrades, >50 reads, 0 exceptions |
| single-flight load: N callers, 1 native load | prototype T1: `native_loads: 1` |
| cancel → quarantine → exactly one fresh reload | prototype T3 |
| bounded pool fails at the deadline, not silently | prototype T4: 0.400 s at 0.4 s budget |
| stale lease fails closed at invoke entry | prototype T5 |
| 50 000 frames never exceed ring capacity; accounting identity holds | streaming prototype: 9/9 |
| no leak at stream stop | streaming prototype debug assertion (host) |
| **device reality** | **not tested** — no device on this host; every timing and thermal claim is a budget |
