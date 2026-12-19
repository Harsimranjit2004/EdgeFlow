# component-architecture.md — components, owned state, and the C ABI boundary (C4 level 2)

Status: **PROPOSED**. Synthesised from the twelve module `DESIGN.md` files. Where two module designs
claim the same responsibility, the disagreement is stated and resolved in §6; the resolution — not
the module text — is normative for this architecture.

Companions: `system-context.md` (environment, trust), `dependency-graph.md` (who may import whom),
`lifecycle-model.md` (states), `memory-ownership.md` (bytes), `api-design.md` (developer surface).

---

## 1. Design rules for the component model

1. **Thin orchestration, not an engine.** A component may own *ordering, admission, lifetime,
   verification and evidence*. A component may not own tensor arithmetic, delegate selection, model
   compilation, or memory arenas belonging to a runtime (mission §35).
2. **Single writer per fact.** Every piece of durable or shared state has exactly one component that
   may mutate it. Other components read it through that component or through an immutable snapshot.
   This is the rule that makes "no component both owns and delegates the same responsibility" checkable.
3. **Decide vs act.** A component that *decides* returns a value; the caller *acts*. The resource
   governor (C10) never evicts an instance — it returns an eviction list. The policy engine (C11)
   never changes concurrency — it publishes knob values. This removes the two hardest bugs in this
   class of system: re-entrant callbacks under lock, and two components racing to free the same memory.
4. **Push down, never up.** A component may call only components below it in `dependency-graph.md`.
   Upward communication is by return value, by immutable snapshot, or by an event on the engine's ring.
5. **No component owns a thread it does not need.** Threads are owned by C0 (control), C1 (I/O),
   C7 (executors), C10 (monitor). Everything else runs on a caller thread or on C7's workers.
6. **Every component must be able to say what it does not do.** §3 has a "does NOT" row for each; a
   component whose "does NOT" list is empty is a component that has absorbed someone else's job.

---

## 2. The component set

Fourteen EdgeFlow components (C0–C13) plus one host contract (H) that EdgeFlow does not own. The
mapping from the twelve mission modules is many-to-one for C0 and C13, which are new, and one-to-one
otherwise.

| ID | Component | From module | One-line responsibility |
|---|---|---|---|
| **C0** | Engine Shell | *(new — composition root)* | owns the object graph, the lifecycle of the engine, and the event ring |
| **C1** | Model Registry & Artifact Store | 01 | the only authority on *which bytes exist* and *which version is active* |
| **C2** | Trust & Install Service | 11 | signature chain, archive hardening, config + kill switch; produces verified bytes for C1 |
| **C3** | Contract Engine | 03 | typed model contracts: parse, four-layer validate, compatibility lattice |
| **C4** | Runtime Adapter Layer | 02 | the `RuntimeAdapter` SPI, registry, resolver, capability + error mapping |
| **C5** | Instance Manager | 04 | native instance lifetime, pooling, leases, quarantine |
| **C6** | Predictor Layer | 05 | named predictors: spec → schema binding → feature assembly → one invocation |
| **C7** | Execution Scheduler | 07 | admission gate, priority queues, worker pool, deadlines, cancellation tree |
| **C8** | Pipeline Engine | 06 | request-graph model, validation, planning; emits tasks, owns no threads |
| **C9** | Stream Engine | 10 | continuous graphs: rings, readiness, timestamps, stream lifecycle |
| **C10** | Resource Governor | 08 | device profile, memory budget, admission decisions, eviction order, degradation levels |
| **C11** | Adaptive Policy | 09 | measurement substrate + hysteresis controller → knob values |
| **C12** | Telemetry Core | 12 | bounded spans/metrics/logs, sampling, privacy schema, exporters |
| **C13** | Binding Layer | — (new) | the only code that knows a language runtime exists; `ef_*` shim + 4 facades |
| **H** | Host Platform Services | host | the ~14 OS facts EdgeFlow cannot port (not an EdgeFlow component) |

### 2.1 Component diagram

```
                 ┌──────────────────────────────────────────────────────────────┐
   app code ────► │ C13 Binding Layer        (Kotlin · Swift · TS · Dart · C++)  │
                 └───────┬──────────────────────────────────────────────────────┘
                         │ ef_* C ABI (opaque handles, ef_status, ef_buf, events)
                 ┌───────▼──────────────────────────────────────────────────────┐
                 │ C0 Engine Shell                                              │
                 │  · handle table · event ring · config apply · shutdown order │
                 └──┬───────┬────────┬────────┬────────┬────────┬───────────────┘
                    │       │        │        │        │        │
        ┌───────────▼─┐ ┌───▼─────┐ ┌▼───────┐ ┌▼──────┐ ┌▼──────────────┐
        │ C6 Predictor│ │C8 Pipe- │ │C9      │ │C1     │ │ C10 Resource  │
        │  Layer      │ │line Eng.│ │Stream  │ │Registry│ │  Governor     │
        └──────┬──────┘ └───┬─────┘ │Engine  │ │+Store │ └──────┬────────┘
               │            │       └───┬────┘ └───┬────┘        │
               │            └─────┬─────┘          │             │
               │                  ▼                ▼             │
               │         ┌─────────────────┐  ┌─────────┐        │
               └────────►│ C7 Execution    │  │ C2 Trust│        │
                         │    Scheduler    │  │ & Install│       │
                         └───┬─────────┬───┘  └────┬────┘        │
                             │         │           │             │
                        ┌────▼───┐ ┌───▼──────┐ ┌──▼──────┐      │
                        │ C5     │ │ C3       │ │(blobs)  │      │
                        │Instance│ │Contract  │ │         │      │
                        │Manager │ │Engine    │ │         │      │
                        └────┬───┘ └──────────┘ └─────────┘      │
                             │                                   │
                        ┌────▼───────────────────────────────────▼──┐
                        │ C4 Runtime Adapter Layer                  │
                        │  executorch · litert · coreml · ort · …   │
                        └────┬──────────────────────────────────────┘
                             │ RuntimeAdapter SPI (separate artifacts)
                        ┌────▼──────┐        ┌──────────────────────┐
                        │ RUNTIMES  │        │ H Host Platform Svcs │
                        └───────────┘        └──────────────────────┘

   cross-cutting, drawn once:  C11 Adaptive Policy → reads C12, writes knobs to C10/C7
                               C12 Telemetry Core  ← every component; depends on nobody
```

Solid arrows are *calls*; the only upward-looking arrows in the product are return values and events.
`C11` is drawn cross-cutting because it is a pure function over snapshots (see §3.11).

---

## 3. Components in detail

Each block: **does**, **owns**, **does NOT**, **fails by**. The "does NOT" row is the load-bearing one.

### C0 — Engine Shell

- **Does**: constructs and owns every other component in dependency order; holds the handle table and
  refcounts; owns `T-CTRL`; serialises config apply and shutdown; owns the single event ring through
  which all core→app notifications pass; exposes `ef_engine_create/destroy`, `ef_abi_version`.
- **Owns**: handle table (slot → object + type tag), event ring (bounded, coalescing), engine state
  machine (`CREATED → STARTING → READY → DRAINING → STOPPED`), the applied-config hash.
- **Does NOT**: make admission decisions, schedule work, load a model, or interpret a manifest. It is a
  composition root plus a lifecycle state machine — deliberately the least intelligent component.
- **Fails by**: refusing to construct (bounded, ≤ 1 ms, no I/O) or entering `DRAINING` and draining in
  a fixed order (C9 → C8 → C7 → C5 → C1 → C0).

### C1 — Model Registry & Artifact Store

- **Does**: content-addressed blob store; manifest persistence; the `acquire/release` lease protocol
  (returns `(version_id, generation, lease)`); activation and rollback in one transaction; eviction;
  crash-repair scan at start; quorum-free dependency resolution over exact pins.
- **Owns**: SQLite database (facts: manifests, versions, blobs, `activation`, `leases`, `audit`), the
  blob directory (bytes), the eviction policy inputs (quota, pins), and `T-IO`.
- **Does NOT**: verify signatures (C2), interpret tensor shapes (C3), decide whether a model may run
  now (C10), or open a runtime handle (C4/C5). It hands out *bytes plus a lease*, never a loaded model.
- **Fails by**: typed refusal (`E_INSUFFICIENT_SPACE` before any byte is fetched, `E_CONFLICT`,
  `E_NOT_FOUND`) or a repair scan that only ever *adds* rows the disk already satisfies.

### C2 — Trust & Install Service

- **Does**: the verification chain in fixed order (transport bound → chunk digests → whole-file digest →
  manifest signature + threshold → freshness/rollback → compatibility predicate → path safety →
  TOCTOU-safe rename); archive extraction with two passes (parse-only, then write); canonical JSON for
  signing; config and kill-switch validation and two-phase apply; the signing-key rotation chain.
- **Owns**: the pinned root set (compiled constant), the staging directory, the extraction limits, the
  applied config document and its hash, the kill-switch sequence high-water mark.
- **Does NOT**: decide which version *should* be active (that is a control-plane instruction to C1),
  download bytes (the downloader is a C1 sub-service; C2 only consumes a completed file), or hold
  model state. It is a **pure function over bytes**: verified artifacts in, typed verdict out.
- **Fails by**: a typed code from the PR01 list, with the staging directory removed and the destination
  untouched — the tested property is "no destination directory on any failure".

### C3 — Contract Engine

- **Does**: parse and validate `contract_version 1` documents; enforce L1 (schema) → L2 (domain) →
  L3 (constraint satisfiability) → L4 (runtime instance values); the compatibility lattice with three
  verdicts; symbol binding across parameters; adapter-specific import (ONNX/Core ML/LiteRT/ET).
- **Owns**: the parsed contract cache keyed by `(artifact_version, contract_digest)`; no mutable state.
- **Does NOT**: shape tensors, allocate buffers, or decide whether a pipeline is valid as a graph
  (C8 does that, using C3's verdicts). It is stateless and side-effect free, which is why it can be
  tested exhaustively on a host.
- **Fails by**: structured errors carrying `{code, method, param, dim_index, expected, actual}` — never
  a bare "invalid input".

### C4 — Runtime Adapter Layer

- **Does**: the `RuntimeAdapter` SPI (`capabilities → validate → load → warmup? → run → close`); the
  runtime registry; resolution from `artifact.format` + device facts to `(runtime, accelerator set)`;
  capability discovery (static table + one cached dynamic probe); native error → EdgeFlow error mapping;
  native handle lease with owner thread.
- **Owns**: the adapter registry, the capability cache, the per-adapter `native_code` mapping tables.
- **Does NOT**: select a delegate (`DELEGATE`, ADR-0202 — it passes `allowed_accelerators` and reads
  back `observed_accelerators`), pool instances (C5), or retry (C7/C5 decide retryability).
- **Fails by**: refusing at resolve/validate time with the missing capability listed per candidate.
  An adapter that fails after `load` is C5's quarantine problem, not C4's.

### C5 — Instance Manager

- **Does**: single-flight native load per `(model, variant, backend-config)`; pooling under a hard cap;
  lease grant/release with version pinning; quarantine after an uncertifiable fault; idle eviction;
  state-bundle ownership for stateful runtimes (exclusive lease by construction).
- **Owns**: the slot table (state, version, lease count, last-used), the instances themselves, and the
  *only* legitimate calls to `adapter.close()`.
- **Does NOT**: admit memory (C10 does; C5 asks before growing), run inference on its own thread (it
  runs on the caller's, i.e. a C7 worker), or decide policy for pool sizing at runtime (C11 supplies
  the concurrency knob; C5 enforces the cap).
- **Fails by**: `PoolExhausted` at the deadline, `StaleLease` if the artifact advanced under a live
  lease (fail-closed at invoke entry), `QUARANTINED` + exactly one fresh load on the next acquire.

### C6 — Predictor Layer

- **Does**: predictor registry and factory; schema resolution at construction (never at first call);
  feature assembly by *name* in *schema order*; duplicate-name conflict detection; typed coercion;
  result stamping with `artifactVersion`; `prewarm()` (schema + instance).
- **Owns**: `PredictorSpec` records, the schema cache keyed by artifact version, the compiled encoder
  keyed by schema hash. It holds **no lease between calls** (§6.5).
- **Does NOT**: schedule, queue, batch, or retry; does not own storage-backed feature providers
  (apps supply `StaticValues`/`Closure`/`Composite` only); does not create views over app data.
- **Fails by**: `ConfigurationError` at construction when a provider name is absent from the schema —
  the defect this layer exists to move from production to developer time.

### C7 — Execution Scheduler

- **Does**: the admission gate order (oversize → deadline feasibility → budget reservation); one queue
  per priority class with deficit round-robin over `feature_id`; the worker pool `T-EXEC-n`; head-of-line
  bypass; deadline timers; the cancellation tree; task state machine; result assembly per failure policy
  (`all_or_nothing` / `best_effort` / `degrade_to`).
- **Owns**: queues, workers, task table, per-class service-rate estimates used for feasibility.
- **Does NOT**: touch tensors, choose a model version (C1/C6), own a graph (C8/C9 own graph shape; C7
  owns only the tasks they submit), or free native memory (the adapter owns that ordering).
- **Fails by**: rejecting at admission with a reason code, expiring at deadline, or cancelling a
  subtree; never by silently exceeding the declared concurrency or budget.

### C8 — Pipeline Engine

- **Does**: request-graph types (node/port/edge/packet), five-stage validation, plan materialisation
  (topological order + dependency counters + edge handles), node task submission, per-node error policy
  (`FAIL`/`SKIP`/`DEFAULT`), subgraph flattening with a preserved trace boundary.
  **Scope narrowed by ADR-0001 (Proposed):** the graph is the *model-call DAG* — model invocations and
  pure transforms. Timestamp bounds, watermarks, per-calculator lifecycle and media-graph packet
  semantics are **not** in core; they live behind the optional MediaPipe adapter.
- **Owns**: compiled plans (immutable per graph version), the op vtable registry, per-run node state
  for stateful ops.
- **Does NOT**: own threads or queues (all work is submitted to C7), fuse tensor operators (runtimes
  do), mutate a graph while running, or decide to build vs wrap MediaPipe (ADR-0001, open).
- **Fails by**: `CYCLE(nodes)` / type-unification errors **at compile time**, or a run that resolves
  `CANCELLED` only after every worker task for that generation is observed complete.

### C9 — Stream Engine

- **Does**: stream graphs (SPSC rings by default), readiness predicates (`align`/`immediate`/`sync_set`/
  `barrier`), timestamp + watermark + `GAP`/`EOS` propagation, per-edge backpressure policy, token-bucket
  rate limiting, camera/audio adapters, replay with `ts_source=SENSOR`.
  **Optional extension (ADR-0001):** compiled out of the v0.1 "lite" profile; the MediaPipe adapter is
  the default path for existing media graphs, and C9 ships only where the model-call DAG cannot express
  the requirement.
- **Owns**: rings and their slot refcounts, `last_ts`/`max_seen_ts` per edge, stream lifecycle state.
- **Does NOT**: inspect C7's queues (the only coupling is task submission + a backlog metric), block a
  producer (illegal on camera/audio/sensor edges), or own buffers past refcount zero.
- **Fails by**: `FAILED(LEAK)` in debug builds when a buffer is alive at `STOPPED`; otherwise counted
  drops that are exported per edge, never silent loss.

### C10 — Resource Governor

- **Does**: device profile construction with per-field provenance; capability classes by predicate;
  budget arithmetic (`base × Π derates`, product not min); admission decisions with a total eviction
  order; the degradation ladder L0–L4 as knob *sets*; pressure/thermal ingestion at 1 Hz.
- **Owns**: `ResourceState` and `BudgetState` immutable snapshots (atomic pointer swap, lock-free
  reads), the committed-bytes ledger, the derate ladder, `T-MON`.
- **Does NOT**: evict an instance (returns a list; the caller closes), enforce concurrency (publishes a
  cap; C5/C7 enforce), or invent a GPU/NPU memory figure (declared or `null`).
- **Fails by**: rejecting admission with one of seven statuses, never by deadlock (O(#sessions),
  allocation-free, never takes a lock a caller holds).

### C11 — Adaptive Policy

- **Does**: the measurement substrate per `(model, variant, runtime, concurrency, thermal)`; the
  hysteresis controller (fast down, 3-window-up); dynamic-concurrency target; variant selection when
  `output_signature` matches; prewarm suggestion; offline calibration at first run.
- **Owns**: bounded per-model statistic rings (~1 KB/model), `baseline_p50`, `inflation_ratio`, dwell
  timers, the decision log (inputs + decision, for auditability).
- **Does NOT**: execute a switch, change a pool size, or downgrade mid-plan. It is a **pure function**
  `(signals, history) → Decision`; C0 applies the decision at the next safe boundary.
- **Fails by**: holding the previous decision (no oscillation), and logging a rejected/ignored decision
  rather than retrying it.

### C12 — Telemetry Core

- **Does**: the closed span-name enum, the fixed histogram ladder, the attribute allowlist, consistent
  head sampling on `trace_id` with an error lane, crash-safe bounded buffers, exporters (local
  ATrace/OSSignposter sink and OTLP).
- **Owns**: span/metric/event buffers, sampling state, loss counters (`dropped_queue_full`,
  `segments_pruned`, `torn_bytes`, `rejected_attr`).
- **Does NOT**: block, throw into, or allocate unboundedly on behalf of its callers; does not accept a
  free-text message or an identifier attribute.
- **Fails by**: dropping data and counting the drop. A telemetry failure must never surface as a
  product failure — that is a testable invariant, not a sentiment.

### C13 — Binding Layer

- **Does**: owns every language-runtime artefact (`jobject` global refs, `jsi::Runtime` affinity,
  `DispatchQueue`, `Isolate`); converts `ef_status` → language error; converts `ByteBuffer`/
  `ArrayBuffer`/`NSData` ↔ `ef_buf` without copying where the platform allows; posts callbacks to the
  right thread; refuses to expose a sync facade for a blocking call.
- **Owns**: the global-ref table, the callback trampolines, the per-language async adapters.
- **Does NOT**: decide anything. A binding that contains an `if` about scheduling, admission or
  caching is a defect; the four bindings must be semantically identical by construction.
- **Fails by**: mapping a core error into a language exception/rejection with the same code; never by
  inventing a code.

### H — Host Platform Services

- **Does**: files/paths/assets, thermal state, memory ceiling and pressure, background permit, network
  state, CPU/GPU/NPU enumeration, thread QoS, clock, log, app visibility. ~14 slots
  (`platform-integration.md` §5).
- **Does NOT**: belong to EdgeFlow. It is implemented per platform by C13's platform half, and the
  simulator substitutes a fake host so the whole core runs on CI.

---

## 4. The C ABI boundary

The ABI is described normatively in `platform-integration.md` §3 and `package-architecture.md` §4. This
section states only what the component model adds.

### 4.1 Handles map 1:1 to components, not to concepts

| Handle | Created by | Owns | Released by | Legal after release? |
|---|---|---|---|---|
| `ef_engine` | `ef_engine_create` | C0 object graph | `ef_engine_destroy` | no |
| `ef_catalog` | `ef_engine_catalog` | view onto C1 (not a second store) | `ef_release` | no |
| `ef_predictor` | `ef_predictor_create` | C6 immutable predictor | `ef_release` | no |
| `ef_pipeline` | `ef_pipeline_compile` | C8 compiled plan | `ef_release` | no |
| `ef_stream` | `ef_stream_open` | C9 stream session | `ef_stream_close` | no |
| `ef_run` | `ef_predictor_predict` / `ef_pipeline_run` | one in-flight run (C7 task tree + C8 plan state) | `ef_run_release` (after terminal) | no |
| `ef_buf` | `ef_buf_alloc` / app-owned | bytes + `ef_owner{release, ctx}` | `owner.release` exactly once | no |

There is **no `ef_session` handle**. Instances and leases are internal to C5; exposing them would
recreate the session object that `modules/04-session-management/DESIGN.md` §7 deliberately avoids. A
`ef_run` is the only user-visible unit of in-flight work, and it is a *request*, not a native handle.

### 4.2 ABI rules (unchanged from the existing architecture docs, restated as component contracts)

1. Opaque handles, intrusive refcount (`ef_retain`/`ef_release`); no pointer is dereferenceable.
2. Every config struct begins with `uint32_t struct_size; uint32_t struct_version;`; unknown trailing
   fields ignored (additive evolution, no soname bump).
3. No exceptions, no RTTI, no STL across the boundary; `ef_status` + thread-local `ef_error`
   (`code`, `domain`, `message`, `native_code`).
4. `ef_buf { void* data; size_t len; ef_owner owner; }`; whoever allocates sets `owner`; the consumer
   calls release exactly once (`memory-ownership.md` §2).
5. No callback while a core lock is held; callbacks carry an `ef_event` value.
6. `-fvisibility=hidden`; versioned symbols; only `include/edgeflow/*.h` ships (C only).
7. Adapter SPI is versioned separately (`EF_ADAPTER_SPI`); the core refuses a mismatched adapter with
   `EF_ERR_ADAPTER_VERSION` at registration time.

### 4.3 What may cross, and what may not

| Crosses the ABI | Does not cross |
|---|---|
| handles, `ef_status`, `ef_error` | C++ types, templates, `std::string`, exceptions |
| `ef_buf` + tensor descriptor (dtype/rank/dims/strides) | intermediate tensors of a pipeline (copy required, costed) |
| graph definition (JSON or builder calls) | compiled plan internals |
| events (progress, state change, span-ready) | telemetry buffers or raw spans |
| config/manifest **documents** (bytes) | `sqlite3*`, file descriptors, `mmap` addresses |

---

## 5. State ownership summary (single writer per fact)

| Fact | Writer | Readers | Persistence |
|---|---|---|---|
| which version is active per scope | C1 (`activation` row, `BEGIN IMMEDIATE`) | C1, C6, C0 (event) | SQLite |
| which blobs exist | C1 | C1, C4 (open by version) | blob dir + SQLite |
| signature/trust verdict | C2 | C1 (gate before install) | audit row |
| contract for a version | C3 | C6, C8 | manifest artifact (digest) |
| instance state / leases | C5 | C0 (stats), C12 | memory only |
| predictor spec / schema cache | C6 | app, C0 | memory (+ app-defined) |
| task/queue state | C7 | C12 | memory only |
| compiled plan | C8 | C7 (as tasks) | memory (content-hashed) |
| stream state / rings | C9 | C12 (counters) | memory only |
| budget / committed bytes | C10 | C5, C7, C11, C12 | memory (snapshot) |
| degradation level / knobs | C11 → applied by C0 | C5, C7, C10 | memory |
| spans/metrics | C12 | app, exporter | bounded ring buffer |
| config document | C2 | all | disk (`effective-<hash>.json`) |

Two rows are worth staring at. **C11 writes a decision but C0 applies it** — that is what stops a
policy from switching a model in the middle of a plan. **C10 writes the budget but never the ledger of
instances** — C5 owns instances, C10 only knows their committed size, and the two are reconciled by
`try_admit` returning the eviction list that C5 executes.

### 5.1 Acceptance check: no component both owns and delegates the same responsibility

Every pair below is a responsibility that two modules tried to own. The left column decides, the right
column acts, and neither does both.

| Responsibility | Decides / owns | Acts | Why not one component |
|---|---|---|---|
| memory admission | C10 (`try_admit`) | C5 opens, caller closes | a governor that closes instances calls upward, under whatever lock the caller held |
| eviction | C10 (orders candidates) | the caller of `try_admit` | same |
| verification | C2 (verdict) | C1 (records) | trust must not write registry state; a failed install must leave no row |
| installation | C1 (persists) | C2 (extracts to staging) | C2 is a pure function over bytes; C1 owns transactions |
| scheduling | C7 (queues, deadlines) | C5 (native execution) | a pool that schedules becomes a second scheduler |
| graph shape | C8 (plans) | C7 (runs tasks) | a scheduler that knows graphs becomes the pipeline engine |
| degradation | C11 (decision) | C0 (applies at a boundary) | policy that executes can switch a variant mid-plan |
| runtime choice | C4 (resolves + validates) | C5 (loads) | an adapter that pools owns two of one handle |
| telemetry | C12 (schema + buffers) | every component (emits) | a writer that blocks changes product behaviour |

---

## 6. Boundary disagreements between module designs, and the resolution

These are the places where the twelve designs, written independently, claim the same territory. Each
resolution is **PROPOSED**; the alternative is named because the choice is not forced by evidence.

### 6.1 Two DAG executors (M06 pipeline engine vs M07 "DAG executor", IO18)

M06 §4 says the worker pool is the global scheduler's; M07 §7 describes its own "Plan of stages (DAG)"
with a `failure_policy`. Read literally, that is two executors and two cancellation models.

**Resolution (PROPOSED): one executor, one planner.** C8 owns *graph → plan* (validation, topological
order, dependency counters, per-node error policy). C7 owns *plan → execution* (queues, workers,
deadlines, cancellation tree, result assembly). M07's `Plan` **is** C8's plan object; IO18 is
implemented by C8's plan runner submitting tasks to C7. No component both defines a graph and runs a
worker pool.
*Alternative:* keep a lightweight DAG runner inside C7 for service-call fan-out and let C8 only handle
"real" pipelines. Rejected: two schedulers means two deadline semantics, two cancellation trees and
two places to fix a deadlock — and the fan-out case is a two-node pipeline, not a different problem.

**Reconciled with ADR-0001 (Proposed, 2026-12-01).** The ADR decides the *scope* question — own the
model-call DAG, do not build a media graph, provide a MediaPipe adapter — and describes that DAG as
living "inside Module 07". This document reads that as a milestone/boundary statement, not an ownership
statement: the planner is C8, the executor is C7, and ADR-0001's own requirement list (dependency
resolution, cancellation trees, deadlines, admission-boundary backpressure) splits cleanly along that
line. Collapsing both into C7 would make one component validate a graph and dispatch its nodes, which is
the shape §5.1 forbids. If ADR-0001 is accepted with the opposite reading, the change is one boundary:
C8's plan type moves into C7 and C8 becomes the optional stream extension only — a re-label, not a
redesign, because the interfaces are already task-shaped.

### 6.2 Two admission authorities (M07 IO13 per-task budget vs M08 per-session admit)

M07 reserves `mem_budget_mb` per task and rejects oversize tasks; M08 admits sessions against a global
budget with a class cap and eviction. Both call themselves admission control.

**Resolution (PROPOSED): C10 is the only memory authority; C7 gates dispatch on a reservation token.**
A session's bytes are admitted once, by C10, when the session is opened (C5 asks). C7's "admission" keeps
only the two checks that are *not* about memory (oversize-vs-device and deadline feasibility) and adds
the reservation token acquired when the session was opened. Consequence: task-level accounting cannot
exceed the session's admitted bytes, so the two ledgers cannot disagree.
*Alternative:* per-task reservations with the governor as a pure calculator. Rejected: a task does not
know its arena footprint until the model is loaded, which is the session, so task-level reservation is
a guess dressed as a guarantee.

### 6.3 Two install journals (M01 SQLite activation vs M11 dual-slot pointer record)

M01 activates by SQLite transaction (pointer + generation + audit, crash-tested 11/11 in the
prototype). M11 §4 activates by a CRC-protected `current.a`/`current.b` slot pair with a 1-byte
selector, also crash-designed. Running both is two authorities for one fact.

**Resolution (PROPOSED): SQLite is the only activation authority; the pointer record is not written in
v1.** Reasons: activation must be atomic across *four* facts (pointer, generation, audit, rollback
epoch) and a file pair cannot do that; the prototype evidence for crash safety is on the SQLite path;
and two journals means two recovery paths, each of which must be tested against the other's crash
states. M11's contribution is preserved where it is unique: the two-pass hardened **extraction**, the
signature/rotation chain, and the config/kill-switch machinery.
*Alternative:* filesystem pointer as authority, SQLite as index. Rejected for v1: it makes
`generation` a file field and puts a `fsync` on the activation critical path (M11 flags that cost as
unmeasured).

### 6.4 Two manifest formats (M01 `model-manifest/v1` vs M11 `edgeflow.manifest/1`)

M01's manifest is a superset: `artifacts[]` with per-file digest/size/role, `runtime` requirements,
`requires`/`conflicts`, `policy` (expiry, pinned, rollback epoch), `signatures[]` with `keyid`+`alg`.

**Resolution (PROPOSED): one format — M01's — with M11's signing rules folded in.** Specifically:
`signatures` is threshold-checked (M11 §1), `policy.expires` is mandatory (M11 §2), `keyid` + a
`rotation[]` chain implement key rotation (M11 §1), and M11's `limits{max_entries,max_file_bytes,
max_total_bytes,max_ratio}` move to the **extraction policy** (config), not the manifest, because they
are client-side protections and a publisher must never be able to loosen them (M11 §2 already says
"tighten, never loosen" — putting them in config makes that structural).
*Alternative:* keep both, one for "bundles" and one for "models". Rejected: the bundle case is a model
with `requires[]`, and two formats is two parsers to harden.

### 6.5 Who holds a lease during a run (M04 lease vs M05 predictor vs M07 task)

M04 returns a `Lease`; M05 calls `lease.run(...)`; M07's `Task` references `model_ref` and inputs but
never a lease.

**Resolution (PROPOSED): the lease is acquired and released by the executor around one task.** C6
holds no lease between calls (it holds a spec and a schema cache keyed by version); C7 acquires from C5
immediately before dispatch and releases after the result is copied or handed off. Rationale: a lease
that outlives a call pins bytes and defeats eviction, and `StaleLease` must be observed at *invoke*
entry (M04 open question 4's current answer), which is only possible if the lease is taken there.
*Alternative:* predictor-scoped leases with revalidation. Rejected: it converts every stale-version
case into a decision about whether to fail a *warm* predictor, and it makes memory accounting depend on
app call patterns.

### 6.6 Session vs instance vocabulary

M04 bans the word "session" (ONNX Runtime owns it) yet exposes `InstanceManager`; M07's text uses
"Session pool"; `threading-model.md` uses `ef_session_*` in the ABI table.

**Resolution (PROPOSED): the word "session" survives only as a historical sketch in
`threading-model.md` §4; the v1 exported surface has no `ef_session_*` function and no `ef_session`
handle** (`api-design.md` §2.5). Internal code and docs use **instance**, **lease**, **slot**, and the
operation that `ef_session_run` was sketching is `ef_predictor_predict` / `ef_pipeline_run` returning an
`ef_run`.
*Alternative:* keep `ef_session_*` as exported aliases. Rejected: an exported alias is a supported
surface, so the SDK would ship two names for one operation and owe compatibility on both.

### 6.7 Streaming: separate queues vs shared scheduler

M07 says one queue per priority class; M10 says the stream engine owns its own rings and the scheduler
never inspects them.

**Resolution (PROPOSED): both are true and the split is the design.** C9 owns *edges* (rings, drop
policy, watermarks); C7 owns *node activations* as `STREAM`-class tasks with
`deadline = ts + budget_ms`, `cancellable=false` once started. A ring is not a queue of work; it is a
buffer between activations. The scheduler sees a backlog metric, not a ring.
*Alternative:* run stream nodes on dedicated threads per graph (MediaPipe's model). Rejected: N graphs
→ N pools → oversubscription, and it removes the global memory view (`modules/06-pipeline-engine/
DESIGN.md` §7).

### 6.8 Thread ownership

`threading-model.md` names `T-CTRL`, `T-IO`, `T-EXEC-n`, `T-MON` but does not say which component owns
them; M08's `T-MON`, M04's "no thread per model", M10's "one node = one task" and M07's worker pool all
imply different owners.

**Resolution (PROPOSED):** `T-CTRL` → C0; `T-IO` → C1 (adapters load on T-IO, never on a caller
thread); `T-EXEC-n` → C7; `T-MON` → C10. C5, C6, C8, C9, C11, C12 own **no threads**. This is stated
as a one-line rule so that "which thread am I on" has one answer per component.

---

## 7. What the component model deliberately does not have

- **No `Manager` per concept.** There is no `DeviceManager`, `RuntimeManager`, `StreamManager` or
  `TelemetryManager` as a separate object; device facts are C10's profile, runtimes are C4's registry,
  streams are C9's session, telemetry is C12's writer. Mission §17 warns against a factory per concept;
  this is the concrete answer.
- **No service locator, no global singleton.** Components are constructed by C0 and passed by
  reference; a static registry would make the simulator unable to substitute a fake host or a mock
  runtime, which is how half the evidence in this repository was produced.
- **No plugin discovery in v1.** Adapters are compiled in or statically linked (iOS forbids otherwise);
  dynamic loading is deferred until a second runtime actually ships (`modules/02-runtime-abstraction/
  ANALYSIS.md` RA02).
- **No cross-process arbitration.** Android and iOS expose no primitive for it (M07 §9).
