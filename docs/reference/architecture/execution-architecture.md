# execution-architecture.md — the path of one request, end to end

Status: **PROPOSED**. Threads and blocking classes are normative (`threading-model.md` §4 is the
acceptance table); every latency in §9 is a **budget to be measured**, never a measurement.

Companions: `data-plane.md` (bytes), `control-plane.md` (metadata), `lifecycle-model.md` (states),
`memory-ownership.md` (who frees what).

---

## 1. Three execution shapes, one engine

| Shape | Entry point | Unit of work | Scheduler class | Repeats |
|---|---|---|---|---|
| **Single prediction** | `ef_predictor_predict` | one model invocation (C6 assembles features, C7 dispatches) | `interactive` / `foreground` | per request |
| **Pipeline request** | `ef_pipeline_run` | a request graph; each node is a task | per node's declared class | per request |
| **Stream** | `ef_stream_open` + `ef_stream_push` | per-timestamp node activations | `STREAM` (non-preemptible) | continuous |

All three converge on the same executor (C7) and the same instance lease protocol (C5). There is no
second thread pool anywhere, which is why admission control and cancellation can be reasoned about
globally rather than per feature.

---

## 2. The warm path (the one that must be fast)

Precondition: engine `READY`, predictor constructed, instance `READY` in the pool, artifact `ACTIVE`,
model bytes resident (or mmap-able). This is the steady state of a shipping app.

```
caller thread (T-UI / T-JS / T-DART)          C7 worker (T-EXEC-n)
──────────────────────────────────────────────────────────────────────
predict(predictor, inputs, opts)
  C13 marshal handles only; no tensor copy
  C6  snapshot spec; resolve feature bindings
  C7  enqueue {class, deadline, token, cancel}
  return ef_run ────────────────────────────► dequeue
                                              arm deadline timer
                                              C5 acquire(version pinned here)
                                                ├ slot READY → reuse
                                                └ miss → single-flight load (T-IO)
                                              C7 dispatch on this worker
                                              C5 adapter.run(instance, tensors)
                                                 ← whole native inference
                                              C5 release lease
                                              C7 assemble result, stamp version
                                              C7 emit span end + metric
ef_run_wait / await ◄──────────────────────── event ring wake
  C13 copy or hand off output buffers
```

### 2.1 Step table

| # | Step | Component | Runs on | Blocking class | Fails with |
|---|---|---|---|---|---|
| 1 | start call: `ef_predictor_predict` / `ef_pipeline_run` | C13 → C0 | caller | `EF_BLOCK_BOUNDED_US(50)` | `EF_ERR_CLOSED`, `EF_ERR_INVALID_ARG` |
| 2 | feature assembly | C6 | caller *before* enqueue (cheap, app-provided closures) or on the worker if a provider is marked slow | bounded by the app's provider | `MissingFeatures`, `FeatureConflict` |
| 3 | enqueue + deadline arm | C7 | caller | none (lock-free or short-held mutex) | `EF_ERR_QUEUE_FULL` if a bounded class queue is full and policy is `fail` |
| 4 | dequeue + admission check | C7 | `T-EXEC` | none | task expires if `now > deadline` |
| 5 | lease acquire | C5 | `T-EXEC` | may block on pool exhaustion until `acquire_timeout` | `PoolExhausted`, `StaleLease` |
| 6 | native load (cold only) | C4/C5 | `T-IO` | IO-class; the worker waits | `LoadFailed`, `RuntimeUnavailable` |
| 7 | `adapter.run` | C4 | `T-EXEC` | `EF_BLOCK_COMPUTE` (whole inference) | runtime error → mapped code; on uncertifiable fault the instance is `QUARANTINED` |
| 8 | release lease | C5 | `T-EXEC` | none | none (idempotent) |
| 9 | result assembly | C7 | `T-EXEC` | none | partial failure per policy (`best_effort` etc.) |
| 10 | completion → caller | C0 ring → C13 | hop to caller's thread | posted, never inline | none |

**Rule R1 from `threading-model.md` is what keeps this honest:** every entry point declares its blocking
class in the header, and the binding generator refuses to emit a synchronous facade for anything above
`EF_BLOCK_BOUNDED_US`. The start call is therefore the *only* call a UI/JS thread makes; `ef_run_wait`
is only legal off `T-UI`/`T-JS`, and the JS/TS surface exposes it as a promise, not a blocking wait.

### 2.2 Why the caller does not wait inside the core

Three reasons, each evidenced rather than stylistic:

1. A native `run` is 10 ms–2 s (M04 §1, warm vs cold), and the main-thread budget is 16.67 ms at 60 Hz
   (`threading-model.md` §3). Waiting inline is an ANR/jank generator.
2. JSI is thread-affine: a core worker cannot touch JS, so any synchronous return of a result to JS
   would have to block the JS thread inside a native call — the exact deadlock `threading-model.md`
   §2.2 forbids.
3. Cancellation has to be observable while the call is in flight; a caller parked inside `run` cannot
   cancel itself.

---

## 3. The cold path (what changes, and what does not)

Cold means: artifact not resident, or no instance. Everything above stays identical; three steps
appear, all of them off the caller's thread.

```
ef_predictor_predict / ef_pipeline_run
  └─ C7 task (class interactive, deadline unchanged)
       └─ C5.acquire → miss
            └─ C5.try_admit → C10 (budget check; may return an eviction list)
                 └─ C5 closes evicted instances (never C10)
            └─ C1.acquire_lease(version) → (version_id, generation, lease)
            └─ C4.validate(artifact, device, options)   ← metadata only, no native calls
            └─ T-IO: open/fadvise/mmap blobs → C4.load → adapter warmup?
            └─ C6.schema(version) → C3 parse + cache (keyed by artifact version)
```

Four properties worth naming:

- **The deadline does not pause while loading.** A cold interactive call that cannot load within its
  deadline fails as `DEADLINE_EXCEEDED` rather than blocking the UI for two seconds. This is a product
  decision: a late result is as useless as no result for interactive features.
- **Loads are single-flight per `(model, variant, backend config)`.** N concurrent callers join one
  load and receive the same classified error if it fails (`modules/04-session-management/DESIGN.md` §1,
  prototype T1: `native_loads: 1` for 8 threads).
- **No verification happens on this path.** Bytes were verified at install; the lease is on an installed
  version. Re-hashing 48 MB on every cold start would be a startup tax with no threat model behind it
  (the TOCTOU window is closed at install time by the fd-bound verify-then-rename rule).
- **`try_admit` is called before load, not after.** An admitted-then-failed load is a budget leak; the
  reverse order means the app learns "this cannot fit" before paying the load.

---

## 4. Pipeline execution

A pipeline run is a plan, not a thread tree.

```
ef_pipeline_run(pipeline, inputs, deadline)
  │ C0/C13 marshal graph inputs into ef_buf handles (one copy at the boundary, §data-plane)
  │ C8: create run state {generation, cancel_token, remaining_deps[], edge queues}
  │ C8: push every node with in-degree 0 to C7 as a task
  ▼
  C7: N workers, any order consistent with the DAG
     node task done → C8: decrement successors' counters
                    → C8: push newly ready nodes as tasks
     node error     → per-node policy: FAIL (cancel run) | SKIP (emit SKIP packet) | DEFAULT
  ▼
  C8: all sinks complete → assemble outputs → resolve run {OK | FAILED | CANCELLED | EXPIRED}
```

Key properties:

- **The pipeline engine owns no threads and no queues of its own.** Node activation is a task; the
  edge buffers are per-run bounded queues (or C9 rings for streams). This is M06 §4's rule and the
  resolution of the "two DAG executors" conflict (`component-architecture.md` §6.1).
- **No node blocks a worker on a full downstream queue.** Under `BLOCK`, the producer node returns to
  the scheduler as `WAITING_ON_EDGE` and is resumed by the consumer's dequeue. That is why a bounded
  pool cannot deadlock on a blocking chain — the prototype measured the naive design stalling after
  one frame at pool=1, capacity=1.
- **Parallelism is bounded by admission, not by node count.** A graph with 12 nodes and a 2-worker pool
  is correct and slow; it is not oversubscribed. That is the deliberate trade: predictable is better
  than fast on a 4-core phone shared with the app's UI.
- **One model invocation = one node.** The pipeline never reaches inside a model; tensor-level fusion
  is the runtime's job (`modules/06-pipeline-engine/DESIGN.md` §1).

### 4.1 Where a pipeline *is* the right tool, and where it is not

| Use a pipeline for | Do not use a pipeline for |
|---|---|
| preprocess → model → postprocess where pre/post are cheap CPU ops the app already owns | anything the runtime already fuses (conv+bn+relu); you would be writing a worse optimizer |
| two or three models whose outputs feed one another (detector → embedder → ranker) | a single model call (use the predictor; a one-node graph is overhead) |
| fan-out with an explicit partial-failure policy | control flow that depends on tensor *values* (no data-dependent branching in v1) |
| camera frame loop with strict freshness | stateful temporal logic — that is C9, with timestamps and watermarks |

---

## 5. Stream execution (C9 — optional extension, not v0.1)

Per timestamp, not per request.

1. Producer (camera/audio adapter) pushes a `Packet{ts, seq, BufferRef}` into an SPSC ring on the edge.
2. Readiness predicate fires for the consumer node (`align` by default: all inputs have a packet at
   `ts` within `tolerance_us`).
3. C9 submits one `STREAM` task to C7 with `deadline = ts + budget_ms`, `cancellable = false`.
4. Worker runs the node (usually a preprocess op, or one model invocation through C5).
5. Output packet goes to the next ring; when nobody consumes it, the drop policy counts the loss.

Timestamps come from the sensor, never from `now()` at callback. `GAP` is emitted once per sequence
discontinuity so stateful nodes can reset filters rather than silently integrating across a hole.
Backpressure, ring sizing and the per-edge policy matrix are in `data-plane.md` §5–6.

---

## 6. Cancellation and deadlines

No runtime in scope offers preemption: TFLite's cancel is a flag checked between ops, Core ML forbids
touching state in flight, ORT has no run timeout. EdgeFlow therefore defines cancellation as **ownership
transfer of an abandoned call**, not interruption (`modules/04-session-management/DESIGN.md` §4).

```
ef_run_cancel(run)                       # ≤ 50 µs, sets a token, never waits
  1. cancel_token set; every queue wait and op entry checks it
  2. queued tasks are removed and resolve CANCELLED with no instance involvement
  3. in-flight native call is NOT interrupted; its outputs are dropped by generation check
  4. the instance that ran it is QUARANTINED (state unknown), closed at last release
  5. the run resolves CANCELLED only after all worker tasks for that generation are observed complete
```

Three consequences that must be in the API docs, because users will otherwise assume posix semantics:

- **A cancelled run may still consume its full compute time.** The GPU does not know it was cancelled.
- **A timed-out instance is never reused.** The runtime cannot prove the op stream stopped; reuse is how
  you get a half-written tensor arena surfacing as garbage numerics an hour later.
- **Cancel is not retried anywhere.** Retry is a policy above the SDK (`modules/11-production-reliability/
  DESIGN.md` §7 gives each code exactly one retryability verdict).

---

## 7. Failure propagation

One direction, one mapping, no swallowed codes.

```
adapter native error ──► C4 maps {domain, native_code} ──► C5 classifies
        │                                                    │
        │                              retryable? ───────────┤ (LoadFailed: once, fresh instance)
        │                              certifiable healthy?  │ (no → QUARANTINED, close at last release)
        ▼                                                    ▼
   C7 task outcome ──► per-node policy (FAIL | SKIP | DEFAULT) ──► C8 run outcome
        │                                                          │
        └──► C7 plan outcome (all_or_nothing | best_effort | degrade_to) ──► ef_run status
                                                                     │
                                                        C13 maps ef_status → language error
                                                                     │
                                                        C12 records span status + error.code
```

Rules:

1. **The first error wins per task; the first fatal error wins per run** under `FAIL`. Other in-flight
   nodes are cancelled, not killed.
2. **`best_effort` never zero-fills.** A missing output is surfaced as absent to the feature; silent
   zeros are how a ranking system quietly returns plausible nonsense (M07 §7).
3. **`degrade_to(fallback)` requires a compatible `output_signature`** — enforced by C1's registry,
   not by the caller.
4. **Every code keeps its vendor detail** in `ef_error.native_code`, because the fallback decision
   depends on it (`modules/02-runtime-abstraction/ANALYSIS.md` RA09).
5. **Telemetry records the failure, never the payload.** A failing input is a code and a bucket, not
   bytes.

---

## 8. Concurrency: what may run at once

| Resource | Bound | Enforced by | If exceeded |
|---|---|---|---|
| worker threads | `min(4, big cores)`, overridable | C7 (construction) | nothing — it is the pool |
| concurrent tasks per class | policy knob from C11 | C7 | queued, then expired |
| instances per `(model, variant, cfg)` | `1` if not thread-safe, else `min(cap_by_memory, callers, 2)` | C5 | block to `acquire_timeout`, then `PoolExhausted` |
| total committed bytes | `budget_mb` (estimate) with hard invariant `committed ≤ budget` | C10 | reject with a reason code, or evict then admit |
| native loads in flight | 1 per key; `downloads.concurrency` (default 2) for network | C5 / C1 | single-flight join |
| streams | admitted like any other task class; a new stream may be refused | C10 + C7 | refused at open, not starved later |

**Deliberately absent:** a global mutex around inference (serialises the app and does not help a runtime
that is already parallel internally), and a thread/actor per model (adds a hop and a thread per model;
on 2–4 cores it is strictly worse than a bounded pool — `modules/04-session-management/DESIGN.md` §2).

---

## 9. Where the time is supposed to go (budgets, not measurements)

| Phase | Budget class | Status |
|---|---|---|
| start-call marshalling | ≤ 50 µs | PROPOSED, to measure per binding |
| queue wait | deadline-driven; p95 predicted from queue depth × service rate | measured **only in simulation**: admission on → 0 budget violations, p95 +100 ms (`prototypes/inference-scheduler`) |
| lease acquire (warm) | ≈ 0 (slot table lookup) | host prototype: acquire p50 0.00 ms / p95 0.02 ms under 200 leases |
| native `run` | device- and model-dependent; not measured anywhere in this repo | **unknown** |
| cold load | 10 ms – 2 s, runtime-dependent | **unknown**; the dominant startup unknown |
| result handoff | one copy unless the platform direct-buffer path is proven | `data-plane.md` §4 |

The only honest planning statement: **the scheduler's contribution is measurable in simulation and
small; the load and run costs are not measurable here at all**, and they dominate. Any architecture
claim that assumes otherwise is a claim without evidence.

---

## 10. What is not on the execution path

Named because each was, at some point, proposed to be there:

- **Signature verification** — install time only (control plane). A per-run re-hash would tax every cold
  start for a threat already closed at install.
- **Contract validation of the graph** — compile time. Runtime validates *instance values* only (L4),
  which is O(rank) per tensor.
- **Downloading** — a background activity in C1, never triggered by a `run`. `prewarm()` explicitly
  never causes a download (`modules/05-predictor-management/DESIGN.md` §4).
- **Config refresh** — applied between runs, never inside one; the applied-config hash is stamped on
  spans so a trace can be interpreted after the fact.
- **Telemetry export** — a separate sink; the exporter dropping is invisible to the caller by design.
