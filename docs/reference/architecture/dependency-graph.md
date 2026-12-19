# dependency-graph.md — module dependency direction and the layering rule

Status: **PROPOSED**. Derived from the twelve module `DESIGN.md` files and the component model in
`component-architecture.md`. The graph in §3 is the normative one; §6 lists the edges that are
forbidden even though they would compile.

---

## 1. The rule, in one paragraph

**Dependencies point down. A component may call only components strictly below it.** There are no
cycles, no upward calls, and no "just this one callback" exceptions. Upward communication happens three
ways and only three: a return value, an immutable snapshot read through a lower component, or an event
placed on C0's ring. If a component finds itself needing to call upward, one of the two components owns
the wrong responsibility — that is a design bug, not an interface problem.

The rule exists because every hard bug class in this system is a *direction* bug: a governor that
evicts while a session runs (upward call from L1 to L2), a telemetry writer that blocks a worker
(L1 into L3), a policy that resizes a pool mid-inference (sideways into C5). Each of those is easy to
write and impossible to test exhaustively, so the architecture forbids the shape rather than debugging
the instance.

---

## 2. Layers

| Layer | Components | May call | Why this level |
|---|---|---|---|
| **L0** | `H` Host Platform Services | nothing in EdgeFlow | it is the OS; EdgeFlow is its caller |
| **L1** | `C2` Trust & Install · `C3` Contract Engine · `C4` Runtime Adapter Layer · `C10` Resource Governor · `C12` Telemetry Core | `H` (C3 and C12: none) | leaf services: pure functions over bytes, specs or device facts, plus the telemetry sink |
| **L2** | `C1` Model Registry & Artifact Store · `C5` Instance Manager | L1 | the two *authorities over resources*: bytes on disk, native handles in memory |
| **L3** | `C6` Predictor Layer · `C7` Execution Scheduler | L2, L1 | request composition and work dispatch; both consume C5 leases |
| **L3′** | `C11` Adaptive Policy (side column) | L2, L1 | a pure function over snapshots that is *applied* by C0, never executed by itself |
| **L4** | `C8` Pipeline Engine · `C9` Stream Engine | L3, L2, L1 | graph-level orchestration; they emit tasks, they do not run them |
| **L5** | `C0` Engine Shell | all | composition root and lifecycle owner |
| **L6** | `C13` Binding Layer | `C0` only | language marshalling; knows nothing else |

`C12` sits at L1 despite being called from every layer. That is a deliberate, named exception: it is a
**sink with no outgoing control flow**. Its API is allocation-light, non-blocking, and returns `void`;
nothing waits on it, and it is the only component allowed to be called from above and below at once.
The exception is safe precisely because the call cannot affect the caller's behaviour.

---

## 3. The graph

Every component appears exactly once. Edge labels: **owns** = constructs and controls lifetime;
**calls** = synchronous API call; **obs** = fire-and-forget observation (C12 only).

```
 L6  ┌────────────┐
     │ C13 Binding│
     └─────┬──────┘  calls
 L5  ┌─────▼──────────────────────────────────────────────────────────┐
     │ C0 Engine Shell                                                │
     └──┬────┬────┬────┬────┬────┬────┬────┬────┬────┬────┬────┬─────┘
        │owns│    │    │    │    │    │    │    │    │    │    │
        ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼
       C1   C2   C3   C4   C5   C6   C7   C8   C9   C10  C11  C12
        │         ▲    ▲    ▲    │    ▲    │    │    │         ▲
        │calls    │    │    │    │    │    │    │    │         │
        ├────────►C2 (verify/extract on install)               │
        ├────────►C3 (compat predicate)                        │
        └────────►H  (fs, clock, net)                          │
                                                               │
 L2  ┌─────────────┐        ┌──────────────┐                   │
     │ C1 Registry │◄───────┤ C5 Instance  │  calls (lease)    │
     └─────────────┘        │   Manager    │                   │
                            └──┬────┬───┬──┘                   │
                               │    │   │                      │
                        ┌──────▼┐ ┌─▼───┐▼──────┐              │
 L1                     │ C4    │ │C10  │ C3    │              │
                        │Adapters│ │Gov. │Contract│             │
                        └───┬───┘ └──┬──┘└───────┘              │
                            │        │                          │
                            ▼        ▼                          │
                        RUNTIMES     H ◄───────────────────────┘
```

The same graph as a checkable edge list (`architecture/dependency_graph.csv` is generated from this
block; see §7 for the verification run):

```csv
from,to,kind,reason
C13,C0,calls,"binding forwards ef_* calls to the engine shell"
C0,C1,owns,"constructs registry; applies activation instructions"
C0,C2,owns,"constructs trust service; applies config/kill switch"
C0,C3,owns,"constructs contract engine"
C0,C4,owns,"constructs adapter layer; registers adapters"
C0,C5,owns,"constructs instance manager"
C0,C6,owns,"constructs predictor layer"
C0,C7,owns,"constructs scheduler and its worker pool"
C0,C8,owns,"constructs pipeline engine"
C0,C9,owns,"constructs stream engine"
C0,C10,owns,"constructs governor and its monitor thread"
C0,C11,owns,"constructs policy engine; applies its decisions"
C0,C12,owns,"constructs telemetry core; owns the sink lifetime"
C1,C2,calls,"install path: verify signature chain then hardened extract"
C1,C3,calls,"install gate: contract compatibility predicate"
C1,H,calls,"blob dir, rename, fsync, quota probe, network for downloads"
C2,H,calls,"staging dir, fsync, clock for expiry checks"
C4,H,calls,"capability probe: cpu/gpu/npu enumeration, dlopen, thread qos"
C5,C4,calls,"load/warmup/run/close through the RuntimeAdapter SPI"
C5,C1,calls,"acquire/release lease: (version_id, generation, lease)"
C5,C10,calls,"try_admit before growing the pool; budget snapshot for sizing"
C5,C3,calls,"L4 instance validation at run entry"
C6,C5,calls,"short lease at construction for schema resolution"
C6,C3,calls,"parse contract; produce feature schema; encode by schema order"
C6,C1,calls,"resolve ModelRef + VersionPolicy to a concrete version"
C7,C5,calls,"acquire lease per task, release after result handoff"
C7,C10,calls,"reservation token check; budget snapshot for feasibility"
C8,C7,calls,"submit node tasks with priority, deadline, cancel token"
C8,C3,calls,"port type unification against contract types"
C8,C10,calls,"validate declared graph memory against budget at compile"
C9,C7,calls,"submit STREAM-class node activations"
C9,C10,calls,"edge byte_cap must fit the graph budget"
C10,H,calls,"thermal, memory ceiling/pressure, low-power, visibility at 1 Hz"
C11,C1,calls,"read-only variant catalogue for degrade-to-smaller-variant"
C11,C10,calls,"read budget snapshot + degradation level"
C11,C12,calls,"read the metric rings it reasons over"
C1,C12,obs,"install/verify/activate spans and byte counters"
C2,C12,obs,"verification outcomes and rejection reasons"
C4,C12,obs,"backend selection and capability spans"
C5,C12,obs,"load/acquire/quarantine spans, session gauges"
C6,C12,obs,"feature assembly and predict spans"
C7,C12,obs,"queue depth, admission decisions, deadline misses"
C8,C12,obs,"per-node and per-subgraph spans"
C9,C12,obs,"per-edge drop counters, latency histograms"
C10,C12,obs,"budget history, admission reason codes, evictions"
```

**Counts.** 14 component nodes (+ the host), 45 edges: 12 owns, 24 calls, 9 observations. Every
component appears at least once; no `(from,to)` pair appears twice (C0→C12 is `owns` only; C11 reads
the metric rings through its single `calls` edge).

---

## 4. Why each *interesting* edge points the way it does

| Edge | If reversed, the failure |
|---|---|
| `C1 → C2` | The trust service would have to know about version rows and transactions, so "verify" and "record" would become one operation and a failed install could leave a row. Today C2 is a pure function: bytes in, verdict out, and C1 only writes after a verdict. |
| `C5 → C10` | If the governor called the instance manager to evict, eviction would run inside an admission decision, under whatever lock the caller held — the exact re-entrancy that `threading-model.md` §5 forbids. Today eviction is a list, executed by the caller who has no lock held. |
| `C7 → C5` | If the pool scheduled, each `acquire` would need a queue and a deadline, i.e. a second scheduler with a second cancellation tree. |
| `C8 → C7` | If the scheduler knew about graphs it would need node semantics, per-node retry policy and SKIP propagation — i.e. it would become the pipeline engine. |
| `C9 → C7` | If the scheduler inspected rings it would need timestamp and watermark semantics; the coupling is deliberately reduced to "submit a task, publish a backlog number". |
| `C11 → C10, C1, C12` (read-only) | If policy wrote into C5/C7 directly it could switch a variant mid-plan and mix output semantics within one result set (`modules/09-adaptive-execution/DESIGN.md` §4). Today it returns a decision; C0 applies it at a boundary. |
| `C13 → C0` only | If a binding could reach C1 or C5 it would reimplement policy per language: four subtly different SDKs. |

---

## 5. Mapping the twelve mission modules onto the graph

The layer rule applies to the mission modules too: a module may not import another module whose
component sits at the same or a higher layer.

| Module | Component(s) | Layer | May import (modules) | May **not** import |
|---|---|---|---|---|
| 01 Model Management | C1 | L2 | 11 (C2), 03 (C3) | 04, 05, 06, 07, 08, 09, 10 |
| 02 Runtime Abstraction | C4 | L1 | — | everything except host |
| 03 Model Contracts & Data | C3 | L1 | — | everything |
| 04 Session Management | C5 | L2 | 01, 02, 03, 08 | 05, 06, 07, 09, 10, 12 |
| 05 Predictor Management | C6 | L3 | 01, 03, 04, 02 | 06, 07, 09, 10 |
| 06 Pipeline Engine | C8 | L4 | 03, 07, 08, 04 | 01 (must go through 07/04), 10, 05 |
| 07 Inference Orchestrator | C7 | L3 | 04, 08 | 01, 06, 09, 10 |
| 08 Resource & Device | C10 | L1 | — (host only) | everything |
| 09 Adaptive Execution | C11 | L3′ | 01, 08, 12 | 04, 05, 06, 07, 10 |
| 10 Streaming Execution | C9 | L4 | 06 (types only), 07, 08 | 01, 04, 05 |
| 11 Production Reliability | C2 | L1 | — (host only) | everything |
| 12 Observability | C12 | L1 | — | everything |

Two entries need a footnote, because they look like violations and are not:

- **06 → 07** is legal even though C8 is above C7: C8 *submits* to C7, which is a downward call. What
  is forbidden is C7 calling into C8, and that is what the arrow direction encodes.
- **10 → 06 (types only)** is a *compile-time* dependency on the shared node/port/packet definitions,
  not a runtime call. Those types live in a header-only `edgeflow/types` module that has no code and
  therefore cannot create a cycle (see §5.1).

### 5.1 The shared-type module

`edgeflow/types` (graph ids, port/type handles, packet, buffer ref, dtype/dims) is header-only and
depends on nothing. It is **not** a component and appears nowhere in §3, deliberately: a types module
that grows behaviour becomes a hidden god-object. The rule is mechanical — if a file in
`edgeflow/types` includes anything from another component, it is in the wrong directory.

---

## 6. Forbidden edges (they would compile; they are still forbidden)

| Forbidden | Why | The bug it causes |
|---|---|---|
| `C4 → C5` | an adapter must not pool or cache instances | two owners of one native handle → double close, use-after-free on teardown (the highest-risk defect class in `modules/02-runtime-abstraction/ANALYSIS.md` RA10) |
| `C5 → C7` | the instance manager must not schedule | a queue per model, deadlines enforced twice, cancellation that misses in-flight loads |
| `C7 → C1` | the scheduler must not read the registry | a dispatch path that can block on a database read; version changes bypass the lease protocol |
| `C10 → C5` | the governor must not close instances | eviction inside an admission decision, re-entrant under the caller's lock |
| `C11 → C5` / `C11 → C7` | policy must not execute switches | variant switch mid-plan; mixed output semantics in one result |
| `C2 → C1` | trust must not write registry state | a verified-but-unrecorded row, or a recorded-but-unverified one |
| `C1 → C4` | the registry must not open runtimes | bytes and handles would share a lifetime; eviction could unmap a live model |
| `C3 → C4` | contracts must not call adapters | adapters would have to depend on C3 for validation → cycle |
| `C8 ↔ C9` | no runtime call either way | two graph engines with two schedulers, which is the MediaPipe failure mode |
| `C12 → any` | telemetry must never call back | a full buffer would block a worker or throw into an inference path |
| `C13 → any but C0` | bindings must not reach internals | four divergent implementations of admission/caching, one per language |

---

## 7. Verification (executed)

The edge block in §3 was parsed and checked mechanically (Python, this host):

| Check | Result |
|---|---|
| every component in the node set appears in ≥ 1 edge | pass (15/15: 14 components + host) |
| every edge endpoint is a declared component | pass |
| no duplicate `(from,to)` pair | pass (45/45) |
| graph is acyclic (Kahn) | pass — topological order: `C3, C12, H, C2, C4, C10, C1, C5, C11, C6, C7, C8, C9, C0, C13` |
| every `calls` edge goes strictly down the layer table | pass, with one documented exception (`C12` obs edges, §2) |
| no node both owns and is owned | pass — `C0` is the only owner, and it is owned by `C13` only for construction |

The check is a 30-line script over the CSV block; it is meant to be re-run whenever an edge is added,
because the failure mode of a layered architecture is not a compile error — it is a slow accumulation
of upward calls that nobody notices until the deadlocks start.

---

## 8. Build-time consequence

The component graph is also the build graph (`package-architecture.md` §1): `libedgeflow_core`
contains C0–C12 and links no runtime; each `edgeflow-runtime-<name>` artifact contains one C4 adapter
plus its engine; C13 lives in the per-platform artifacts. A violation of §3 or §6 therefore shows up
twice — once in review, once as a link error in a runtime pack that suddenly needs a core symbol it
should not have.
