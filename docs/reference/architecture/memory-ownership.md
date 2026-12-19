# memory-ownership.md — who owns which bytes, and who is allowed to free them

Status: **PROPOSED**. Two of the four rules below are enforced mechanically (owner callback, intrusive
refcount); the other two are enforced by the component boundary and tested by the prototypes' leak
assertions.

Scope: allocation, ownership transfer, release and accounting. The bytes themselves are described in
`data-plane.md`; the budget arithmetic is in `control-plane.md` §2.8 and
`modules/08-resource-device-management/DESIGN.md` §4.

---

## 1. The four rules

1. **One owner per byte at any instant.** Ownership transfers are explicit: `move` (single owner, source
   invalidated), `retain` (refcount++), `release` (refcount--, free at zero).
2. **Whoever allocates sets the release.** `ef_buf.owner{release_fn, ctx}` is not optional; a buffer
   with a null owner is invalid, and a consumer that frees a buffer it did not receive ownership of is a
   bug the debug build detects.
3. **Whoever admits the memory accounts for it.** The budget ledger (C10) and the instances (C5) are
   reconciled at admission: `try_admit` returns what must be evicted, C5 executes it. C10 never closes
   an instance; C5 never admits bytes.
4. **A lease pins, it does not allocate.** A lease holds a reference to an installed version (and
   therefore to its mapping), which prevents eviction. It never owns a tensor, an arena or a pool block.

Rule 4 is the one that keeps the model honest: it means memory accounting is *static per session*
(weights + arena + declared accelerator bytes), not a function of how many times the app called
`predict`.

---

## 2. The ownership matrix

| Resource | Allocated by | Owned by | Freed by | Freed when | Accounted in budget? |
|---|---|---|---|---|---|
| Model weights (blob bytes) | publisher | C1 blob store | C1 eviction | no lease, not active/previous/pinned, quota pressure | yes, **once per `(model hash, runtime)`** even if N sessions share it |
| `mmap` view of a blob | C1 (on acquire) | C1 per version | C1 | last lease on that version released | no (it is the same bytes, mapped) |
| Native instance (handle + arena) | adapter, through C5 | C5 slot | C5 (`adapter.close`) | `leases == 0` and draining/evicted | yes, `measured_instance_bytes` from the adapter — never estimated |
| Accelerator reservation | declared by adapter/app | C5 slot | C5 | instance close | yes, as **declared**, or `null`/0 if unknown (no fabrication) |
| Pipeline intermediates | C8 plan, from C pool | run | run, back to pool | end of run (or per-node when refcount hits zero) | via pool cap, not the session budget |
| Stream ring slots | C9, from C pool | ring | ring/pool on refcount 0 | packet consumed or dropped | via `byte_cap` per edge |
| App input buffers | app | app | app | after the start call returns, or after the run completes if the app opted into a lease | no (app's memory) |
| Output buffers | adapter or C pool | run → caller | caller (or pool) | after the caller releases, or after copy into the app's buffer | transient |
| Telemetry buffers | C12 | C12 | C12 | ring wrap / segment prune | no; bounded by construction |
| JNI global refs | C13 | C13 table | delete on release | handle release / teardown | n/a (counted: table cap, debug leak report) |
| Config / manifest documents | C2/C1 | C1 | C2/C1 | on replace | no (KBs) |

**Two rows that are usually got wrong and are stated explicitly:**

- **Shared weights are counted once per `(model hash, runtime)`**, not once per session. Two sessions of
  the same model on the same runtime share the mapped weights; charging twice would make the budget
  reject a workload that actually fits (`modules/08-resource-device-management/DESIGN.md` §4.1).
- **GPU/NPU memory is never budgeted.** No platform API reports it, so `declared_accel_bytes` is the
  app's declaration and the arithmetic treats it as an estimate, labelled as such. A fabricated budget
  is worse than an admitted gap.

---

## 3. Handle lifetime (intrusive refcount)

```c
ef_engine* e = NULL;
ef_status st = ef_engine_create(&cfg, &e);      /* rc = 1 */
ef_catalog* c = ef_engine_catalog(e);           /* borrows; rc unchanged, owned by e */
ef_retain(c);                                   /* rc = 2 if the app keeps it */
...
ef_release(c);                                  /* rc = 1 */
ef_engine_destroy(e);                           /* drains, then rc = 0 */
```

- Handles are intrusive-refcounted; `ef_release` on a null handle is a no-op; use after release is
  `EF_ERR_CLOSED` in debug and undefined in release (documented, because a freed slot can be reused).
- **No handle outlives its engine.** `ef_engine_destroy` drains; a `ef_run` still running makes it
  return `EF_ERR_BUSY` rather than blocking a UI thread.
- **No internal pointer escapes.** Callers never receive an `Instance*`, an adapter handle, or a
  `sqlite3*`; only `ef_*` handles and `ef_buf`.

### 3.1 Thread-of-free rules

| Object | May be freed on | Mechanism |
|---|---|---|
| instance | any thread, but only by C5 | slot table lock held for the table update only; `adapter.close` outside it |
| `ef_buf` from a pool | the releasing thread, or a deferred reclaimer | `LATEST_ONLY` overwrite must be O(1) in the push path, so the deleter may be deferred |
| telemetry segment | C12's writer thread | single writer, reader truncates |
| JNI global ref | the thread that created it | `DeleteGlobalRef` on the creating thread; the table records the owner thread |
| mapped blob | C1 | `munmap` then close; eviction takes `flock` first |

**No lock is held while freeing.** This is the same rule as "no callback under a lock", for the same
reason: a destructor that calls back into a component which is waiting on that lock is the classic
self-deadlock.

---

## 4. mmap lifetime

```
acquire(version) ──► open fd, fstat, mmap PROT_READ MAP_PRIVATE ──► lease
run ──► adapter reads through the mapping (zero copy where accepted)
release ──► refcount--; at 0 munmap + close
evict ──► flock(exclusive, non-blocking) ──► if shared lock held, skip this pass
        ──► unlink; the inode lives until the last mapping closes
```

- **Never `ftruncate`.** On Linux/Android, unlink of an open file is safe for the holder; SIGBUS comes
  from truncation, not unlink. The system forbids truncation outright.
- **The `flock` is belt-and-braces**, not the primary mechanism: the refcount is. It exists because a
  runtime may have mapped a file without telling us.
- **Dedup interaction**: a blob is deleted only when no `version_files` row references it, so evicting a
  version deletes only its unique blobs. A shared tokenizer survives.

---

## 5. Budget accounting vs actual ownership

These are deliberately two ledgers, with one reconciliation point.

```
C10 (governor)                      C5 (instance manager)
  committed_mb  ──── try_admit ────►  slot {weight, arena, accel}
  budget_mb                           leases, state
       ▲                                   │
       └────── report(committed) ◄─────────┘  on open/close only
```

- The governor's `committed_mb` changes only at instance open and instance close — not per run.
- `committed_mb ≤ budget_mb` after every admission is a **hard invariant** (pure internal arithmetic).
- `budget_mb` matching physical reality is an **estimate**: iOS's `os_proc_available_memory` is advisory
  and documented as uncacheable; Android exposes a managed-heap class that says nothing about native
  allocations. The design therefore states which quantities are guarantees and which are guesses
  (`modules/08-resource-device-management/DESIGN.md` §4.2).
- **Reserved headroom** (64 MB, PROPOSED) absorbs allocator fragmentation, runtime scratch and the gap
  between declared arena and resident pages. It is the first number to calibrate, and it is a policy
  parameter, not a constant in code.

---

## 6. The five ways memory bugs happen here, and the defence for each

| Bug class | How it would happen | Defence | Detected by |
|---|---|---|---|
| **Double free of a native handle** | adapter and pool both close the instance | only C5 calls `adapter.close()`, exactly once (I2); adapters have no close path of their own | slot-table assertion; prototype T2 |
| **Use after eviction (mmap)** | eviction unlinks while a runtime holds a mapping | lease pinning + `flock` skip + never truncate | registry lease tests; debug `E_USE_AFTER_RETURN` |
| **Arena half-written after a fault** | running again on an instance whose `Invoke` aborted | `QUARANTINED`; only `instance_healthy()==true` permits reuse, default false for native faults | T3 |
| **Leaked lease pinning memory** | app drops a handle without releasing | `force_close_after` escalation; debug leak report at shutdown | pool stress test (200 leases, `in_use == 0` at end) |
| **Buffer escapes its pool** | app keeps an `ef_buf` past the run | owner callback contract; pool buffers carry a `pool_id` that is invalidated at run end; copying into app memory is the supported path | debug poison + validator |

The general principle: **each of these is prevented at one place, and that place is named above.** A
memory model with two defences for the same bug is a memory model with two things to keep in sync.

---

## 7. Ownership at the language boundaries

| Boundary | Who owns after the call | Mechanism |
|---|---|---|
| Kotlin → core (input) | core borrows for the call; app may opt into a lease | direct `ByteBuffer`; global ref only if the core must retain the object |
| core → Kotlin (output) | core owns until copied into a caller buffer; then app owns | copy into `ByteBuffer` or hand a pooled buffer with an explicit release |
| Swift → core | same, via ObjC++ shim; `NSData` copied, `CVPixelBuffer` retained into the owner | `CFRetain`/`CFRelease` in the deleter |
| core → Swift | same | the shim wraps the `ef_buf` in a class whose `deinit` releases |
| JS → core | `ArrayBuffer` borrowed for the call; external ownership only when the adapter accepts it | `jsi::ArrayBuffer` with a custom deleter |
| core → JS | copy into a JS-owned typed array (the safe default) | no JS object may own native memory past the call |
| Dart → core | `Pointer` borrowed; `asTypedList` view is only valid during the call | the wrapper copies if the app retains it |

The rule behind the table: **the side that allocates is the side that frees, and the language boundary
never transfers ownership implicitly.** Every implicit transfer is a bug waiting for a GC pause to
expose it.

---

## 8. Debug instrumentation (how the rules are checked, not just stated)

| Instrument | What it catches | Cost |
|---|---|---|
| Owner-canary on `ef_buf` | double release, release by non-owner | debug only |
| Poison-on-return for `borrowed` | storing a borrowed buffer past the call | debug only |
| Lease leak report at engine destroy | unreleased leases, live buffers at stream stop | debug only |
| Global-ref table cap + leak report | JNI references held across calls | debug only |
| `estimate_vs_resident` delta where measurable | headroom constant being wrong | sampled, 1 Hz |
| Arena accounting check at `open` | adapter's declared arena ≠ measured | per load, cheap |

None of these run in release builds except the last two, because their cost is unbounded and their
value is developer-time.
