# Implementation Roadmap — Deliverable 14

Status: **PROPOSED plan over CONFIRMED research.** Date 2026-12-01.
Inputs: `coverage/feature_coverage.csv` (173 decisions), `coverage/scope_adjustments.csv`,
`final/FINAL_FEATURE_SCOPE.md` (tiers), `final/BUILD_REUSE_DELEGATE_MATRIX.md`,
`competitors/DIFFERENTIATION.md`, `decisions/architecture-decisions/ADR-0001-pipeline-engine-boundary.md`,
`modules/*/DESIGN.md`, `prototypes/*/RESULTS.md`, `benchmarks/methodology.md`,
`modules/11-production-reliability/{THREAT_MODEL,FAILURE_MODES}.md`,
`modules/08-resource-device-management/{ANALYSIS,PROTOTYPE_SPEC}.md`.

## 0. Rules this document obeys

1. **No device measurement exists in this repository.** `ENVIRONMENT.md` records no adb, no Android SDK,
   no emulator, no Xcode, no iOS device. Every "must be measured on device" line below is a *to-do*, never
   a result. No latency, thermal or memory figure in this file is a claim.
2. **Effort is an ESTIMATE and is labelled as one.** The basis is stated once in §1.3 and is not repeated
   at every row; nothing here is a commitment, a velocity measurement, or a quote.
3. **Scope is not re-decided here.** Feature tiers come from `final/FINAL_FEATURE_SCOPE.md`. Where this
   roadmap disagrees with that document it says so explicitly (§2) rather than silently changing a tier.
4. **Gate = a command plus a number.** A milestone is closed when a named suite passes and a named
   measurement exists, not when a document says the work is done.

---

## 1. What is actually being built (and why this order)

### 1.1 The product line the evidence supports

`competitors/DIFFERENTIATION.md` §4 and §6 converge on one shape: **a thin adapter, a signed registry, and
a scheduler that owns a memory budget** — not a 173-feature SDK. Three claims survive the competitor
matrix:

| Claim | Evidence | Consequence for sequencing |
|---|---|---|
| Artifact delivery is commoditised (`Play AI packs` free on Android; Octomil sells the control plane; Xybrid is Apache-2.0) | `competitors/play-on-device-ai/README.md`, `competitors/octomil/README.md`, `competitors/xybrid/README.md` | Build the *manifest and the trust chain*, not the transport. Transport is a delegate (`MM05`). |
| Runtime abstraction is already provided by every runtime | `frameworks/COMPARISON.md` §2; `modules/02-runtime-abstraction/ANALYSIS.md` §0 | Adapter must be **thin and non-owning**; the ordering risk is adding capability the runtime already owns. |
| Nobody schedules multiple models under one memory budget | `DIFFERENTIATION.md` §2a (STRONGLY_INFERRED whitespace); Octomil documents "unload between steps" as *app* advice | Scheduler + admission is the moat and the highest-risk item — it must be validated on device before any GA claim. |

### 1.2 Dependency order (why the milestone sequence is forced)

```
M0 defect closure ──► M1 manifest/registry ──► M2 signing/verification ──► M3 runtime adapter
                                                                              │
                                    M4 session/predictor leases ◄─────────────┘
                                              │
                                    M5 scheduler + admission  ◄── v0.1 ENDS HERE
                                              │
                        ┌─────────────────────┴──────────────────────┐
                   M6 orchestrator (model-call DAG)             M7 observability
                        │                                      (span schema needs
                        ▼                                       M6's stage names)
                   M8 contracts + predictor registry
                        │
                        ▼
                   M9 reliability / adaptive / resource signals
                        │
                        ▼
                   M10 platform surfaces (streams, packaging)
```

The order is not stylistic; each edge is a hard dependency found in the module designs:

- **M2 cannot precede M1**: the signature is over the manifest canonical bytes, and the manifest is the only
  input to the install gate (`modules/01-model-management/DESIGN.md` §2.1 rule 2).
- **M3 cannot precede M2**: the compatibility predicate in the verification chain (`DESIGN.md` §7 item 6)
  needs a resolved runtime identity to evaluate `[min_version, max_version]`.
- **M4 cannot precede M3**: a lease needs something to lease. `modules/04-session-management/DESIGN.md` §8
  shows the thread-safety matrix is defined *in terms of* `runtime.threadSafe` — an adapter capability.
- **M5 cannot precede M4**: admission reserves bytes for a session that the pool will actually create;
  `modules/07-inference-orchestrator/DESIGN.md` §1 shows the pool directly under the dispatcher.
- **M6 cannot precede M5**: the model-call DAG (`ADR-0001` decision 1) is executed *by* the scheduler's
  admission boundary; building the DAG first produces a second queue.
- **M7 cannot precede M6**: the span schema's stage enum and the pipeline trace model are derived from the
  orchestrator's stage names (`modules/12-observability-tooling/DESIGN.md` §2). Instrumenting before the
  stage vocabulary exists guarantees a schema rewrite.

### 1.3 Effort basis (ESTIMATE)

- **Team assumed:** 3 engineers (2 fluent in Kotlin/Swift + JNI/ObjC++, 1 C++/infra) plus a part-time
  QA/device-lab owner. Basis: the surface in v0.1 is a C++ core, a C ABI, two platform bindings and one
  runtime adapter; that is not a one-person job within a release cycle.
- **Envelope:** `final/FINAL_FEATURE_SCOPE.md` §"What this scope costs" states **~3–5 engineer-months** for
  the 31-feature v0.1, and `DIFFERENTIATION.md` §4 independently states **~3–4 engineer-months** for a
  narrower cut. This roadmap allocates the overlapping envelope across M0–M5 by feature count and integration
  risk. **The allocation is arithmetic on someone else's estimate, not data.**

| Milestone | Feature count | ESTIMATE (engineer-weeks) | Why it is not cheaper |
|---|---|---|---|
| M0 | 0 | 1.0–1.5 | C++ port of the policy + CI + 4 defect fixes with regression tests |
| M1 | 6 | 3.0–4.0 | Crash-consistency harness, canonicalisation, quota eviction |
| M2 | 4 | 2.0–2.5 | 20-fixture attack corpus; crypto and trust-set plumbing |
| M3 | 2 | 3.0–4.0 | C ABI, one real adapter, ASan/LSan soak, two platform bindings |
| M4 | 7 | 2.0–2.5 | Lease/pool concurrency correctness; stale-lease rule |
| M5 | 12 | 4.0–5.0 | The moat; platform signal plumbing on two OSes; property tests |
| **v0.1 total** | **31** | **15.0–19.5** (≈3.5–4.5 engineer-months) | matches both independent envelopes in the repo |
| M6–M10 | 113 | 23–32 (**ESTIMATE**, lower confidence) | larger surface, less evidence per feature, device-bound |

- **Unknowns that dominate the estimate, in order:** (1) device-lab availability (a gate that needs a phone
  cannot be parallelised); (2) how much platform glue the first adapter needs on each OS — no JNI/ObjC++
  round-trip cost is published anywhere (`final/OPEN_QUESTIONS.md` A5); (3) whether the admission policy
  survives contact with jetsam, which could force a second design iteration on M5.
- **Calendar is dominated by device latency, not coding.** Each device-dependent gate needs a lab device,
  a scripted workload and a person to read traces. Calendar to v0.1 gate: **ESTIMATE 20–30 weeks** with
  three engineers and a lab available from week 1; the same work with the lab arriving at week 12 does not
  compress.

---

## 2. Scope reconciliation: one contradiction, resolved explicitly

`DIFFERENTIATION.md` §4 describes v0.1 surface 2 as "`edgeflow-runtime`: one `Predictor` interface
(Module 02 + 05, lightly 03)". `FINAL_FEATURE_SCOPE.md` puts **all of Module 05 in v0.2** (31-feature v0.1
contains no `PM*` feature). Both cannot be true.

**Resolution taken here:** v0.1 exposes a `Predictor` **type** whose implementation is a `Session` lease
(`SM07`) over a resolved adapter (`RA01`/`RA03`). That is an API *name*, not a Module 05 feature. Module 05's
actual features — `PM01` registry, `PM02` factory, `PM04` request, `PM06` input providers — land in **M8**
(v0.2), and v0.1 callers use `session.run()`. Rationale: `FINAL_FEATURE_SCOPE.md` is the later document,
carries the tier counts, and its v0.1 set is the one checked against the competitor matrix. If the product
owner prefers the `DIFFERENTIATION.md` framing, the cost is `PM04` + `PM06` + `PM12` moving from M8 into M4
(**ESTIMATE +1.0–1.5 engineer-weeks**), not a resequencing.

`final/FINAL_FEATURE_SCOPE.md` also lists `MM08`/`MM10` (activation, rollback) are v0.1 while `PR07` (atomic activation)
and `PR08` (interrupted-operation recovery) are v0.2. That is not a scope hole: **M2 delivers the mechanism**
(staging → fsync → rename → pointer flip, `modules/11-production-reliability/FAILURE_MODES.md` §1
Install/Activate) and M9 delivers the formal recovery state machine and its soak tests. M2's gate must not be
weakened on the grounds that "PR07 is v0.2".

---

## 3. Milestones

Each milestone lists: **Scope** (feature IDs), **Depends on**, **Work**, **Exit gate** (command + threshold),
**Device measurements required before the gate closes**, **Deferrable**.

### M0 — Pre-0.1: defect closure and CI baseline

**Scope:** no new features. Closes the four defects the Module 08 simulation produced, and turns the host
prototypes into a gate.

**Depends on:** nothing. This milestone exists because `modules/08-resource-device-management/PROTOTYPE_SPEC.md`
§6 records defects in the *reference admission policy* that would otherwise be copied into the C++ core.

| ID | Defect (as found) | Required fix | Regression test |
|---|---|---|---|
| **F1** | Thermal `CRITICAL` is a no-op relative to `SEVERE` — ladder probe shows 491 MB at both (`PROTOTYPE_SPEC.md` §5, §6) | Add an explicit `×0.50` step at `CRITICAL`; assert `budget(CRITICAL) < budget(SEVERE)`. (`LIGHT` staying equal to `NONE` is deliberate and must be documented as such — the defect is that `CRITICAL` adds nothing, not that every step must differ.) | `ladder_probe()` asserts `budget(CRITICAL) < budget(SEVERE)`; golden ladder file changes |
| **F2** | A pinned background artifact is blocked by the class cap (`s5` initially rejected the pinned session) | Pinning bypasses class caps but **never** the global budget; the bypass is stated in the spec, not just the code | `s5` admits the pinned MAINTENANCE session and still rejects the background one with `class_cap` |
| **F2b** | Class-cap accounting counts *pinned* background bytes, so one pinned background model starves every other background session | Cap counts **evictable** bytes only; pinned bytes are excluded from `bg_used` | Pinned 150 MB + two 60 MB background requests on a 436 MB budget: both background requests admitted; previously the second was rejected `class_cap` |
| **F3** | `OUTRANKED` is the correct outcome in `s2` but is surprising: a small background job is refused while 380 MB sits in an interactive session | Every rejection returns the **blocking victim** (`sid`, priority, bytes) so the app can close it explicitly; the reason code stays `OUTRANKED` | `s2` asserts `decision.victim == "llm_main"` and that no session was evicted |

**Work also in M0:**

1. Port the Python admission policy to C++17 and replay the same scenarios as a `ctest` suite with a golden
   decision file; `PROTOTYPE_SPEC.md` §8 already specifies the port (fixed-capacity array, integer MiB math,
   no allocation in `try_admit`).
2. Stand up CI as described in §7. **Note a real blocker found while reading the artifacts:**
   `modules/06-pipeline-engine/prototype/tsan.log` reports **17 ThreadSanitizer warnings**, all under the
   deliberate deadlock test (`edgeflow_pipe.cpp:286`) whose producer thread is intentionally abandoned.
   `ADR-0001` describes the ring as "TSAN clean"; that is true of the ring, not of the binary. CI cannot gate
   on TSAN until that test is either quarantined as an expected-failure target or its teardown is joined.
   **Do not enable a TSAN gate before this is resolved** — a permanently-red gate trains people to ignore it.
3. Preserve **F4 (determinism)**: `PROTOTYPE_SPEC.md` §6 records that traces are byte-identical across runs
   because there is no wall clock and no RNG. The C++ port must keep that property, and CI must diff the
   output as a golden file.

**Exit gate:**
- `python3 modules/08-resource-device-management/prototype/admission_sim.py` exits 0 and its printed ladder
  shows CRITICAL < SEVERE; the new `s5`/`s2` assertions pass.
- C++ port: 9 scenarios + 2 000 randomized operations, `committed ≤ budget` after every operation, decision
  trace byte-identical to the Python golden file.
- `benchmarks/scripts/run_all.py` runs green from a clean checkout on a 2-vCPU runner
  (expected: registry 11, pool 8, scheduler 11, streaming 9 tests; observed on the research host as 11/11,
  8/8, 11/11, 9/9 in `prototypes/*/RESULTS.md`).
- `modules/11-production-reliability/prototype` 13/13 archive-hardening tests.

**Device measurements required:** none. This is the only milestone that can close entirely on a host.

**Deferrable:** nothing. F1/F2/F2b/F3 are pre-0.1 by definition — a scheduler that ships with a dead thermal
step and a self-starving class cap is worse than no scheduler, because it fails silently.

---

### M1 — Manifest and registry

**Scope:** `MM01` Model Registry, `MM02` Model Identity (EXTEND), `MM03` Model Manifest, `MM05` Model Download
(DELEGATE), `MM06` Model Installation, `MM11` Model Cache. *(6 features)*

**Depends on:** M0.

**Work:**
- Canonical manifest (JSON Schema draft 2020-12, RFC 8785 canonicalisation for signing) per
  `modules/01-model-management/DESIGN.md` §2; the schema and a valid example already exist in that document.
- SQLite index + content-addressed blob store with the DDL in `DESIGN.md` §3.2 (executed and verified there);
  staging → fsync → rename → pointer flip, adopting the crash points proven in
  `prototypes/model-registry/RESULTS.md` (kill before version dir, kill after version dir, before activation).
- Download is **delegated**: `MM05` wraps the platform downloader and the RN ExecuTorch/OCI resumable-pull
  semantics already recorded in `BUILD_REUSE_DELEGATE_MATRIX.md`. Do not write a transport.
- Cache/quota eviction (`MM11`) with the ordering rule in `DESIGN.md` §6 (unpinned first, LRU, then size).

**Exit gate:**
- Registry suite ≥ 11/11 (existing) plus: canonicalisation vectors (RFC 8785) pass; 1 000 install/rollback
  cycles on a 200 MB synthetic artifact produce zero orphan directories and zero partial reads;
  a concurrent reader loop observes no partial manifest across ≥ 12 activations (existing test, kept).
- Kill harness: SIGKILL at each of the 4 documented kill points, `recover()` returns clean state every time.
- Disk quota: filling the cache evicts in the documented order and never evicts a pinned version.

**Device measurements required before the gate closes:**
- `fsync` + rename cost per install on each lab device class (phone flash is 10–100× the host's disk —
  `benchmarks/methodology.md` §4). This sets the install-time budget, which does not exist today.
- Forced power-cut (lab rig, battery pull or `adb`-driven abrupt kill) after rename but before pointer flip:
  the artifact must be inert and the previous version must still serve.
- Cold-start cost of opening the SQLite index with 50 cached models (`FAILURE_MODES.md` §3 lists this as
  "must be measured").

**Deferrable:** delta/patch download (deliberately not built — Play does it at the distribution layer,
`DESIGN.md` §8); multi-publisher delegation and the full TUF role set (`MM12` dependency resolution is M10).

---

### M2 — Signing, verification, atomic activation and rollback

**Scope:** `MM08` Model Activation, `MM09` Model Updates, `MM10` Model Rollback, `MM14` Artifact Verification.
*(4 features)*

**Depends on:** M1 (the manifest is what gets signed).

**Work:** implement the 8-step verification chain in `modules/01-model-management/DESIGN.md` §7 verbatim —
transport bound, chunk digests, whole-file digest, manifest signature with a ≥2-key root set, freshness +
`rollback_epoch`, compatibility predicate, path safety, TOCTOU rule. Harden extraction with the 13 tests in
`modules/11-production-reliability/prototype/secure_extract.py` (Zip Slip, links, duplicate members, ratio and
entry caps — all currently passing). Activation is a pointer flip under a generation counter; rollback reverts
the pointer and keeps both blobs verifiable.

**Exit gate:**
- A 20-fixture attack corpus passes: traversal, absolute path, symlink, hardlink, duplicate member, archive
  bomb, truncated chunk, wrong digest, forged signature, expired manifest, downgrade, version gap,
  unknown format, over-size, over-entry-count, non-UTF-8 name.
- Any single tampered byte deletes the **whole bundle** and nothing is handed to a parser
  (`FAILURE_MODES.md` §1 Verify rows).
- `rollback_epoch` monotonicity rejects a replayed older manifest; `expires` rejects a frozen one.
- Rollback restores the predecessor with both blobs verifying (existing registry test, extended with signature).

**Device measurements required:**
- Ed25519 verify + full chain wall time for a 100 MB, ≤ 64-file bundle on each device class
  (`FAILURE_MODES.md` §3: "must be measured per device class"). If it exceeds an interaction, verification
  must move off the activation path and activation must be lazy.
- Rollback latency under one interaction.
- Cost of loading the pinned trust set at cold start.

**Deferrable:** on-device provenance verification (sigstore/Rekor stays server-side — the device cannot
verify it offline, `THREAT_MODEL.md` §7.1); threshold signing beyond the 2-root minimum.

**Explicit non-goal:** signature ≠ safety. A signed artifact can still crash the host app through a parser
bug (`THREAT_MODEL.md` AT9–AT11). M2 must not be described as making models "safe", only
"authentic and unmodified" — see `final/TECHNICAL_RISKS.md` R02.

---

### M3 — Runtime adapter (one runtime, done properly)

**Scope:** `RA01` Runtime Adapter Interface, `RA03` Runtime Resolver. *(2 features)*

**Depends on:** M2 (the compatibility predicate needs a runtime identity to check).

**Work:** the `RuntimeAdapter` contract from `modules/02-runtime-abstraction/ANALYSIS.md` §"Cross-cutting",
with every capability field defaulting to **UNKNOWN rather than a guessed `true`**. One real adapter
(ExecuTorch, the primary per `DIFFERENTIATION.md` §4) plus a stub for contract conformance. The C ABI is the
only cross-language surface (`architecture/CROSS_PLATFORM_COMPARISON.md` §5: hand-written `ef_*`, opaque
handles, struct-size negotiation; C++17, exceptions/RTTI off at the boundary). Resolver returns a structured
`CompatibilityError` listing the missing capability *per candidate*, because M5's fallback and the user-facing
error both need that reason.

**Exit gate:**
- Contract conformance suite: both adapters pass the same suite (create, run, cancel, close, double close,
  close-during-run, bad bindings, unsupported accelerator, version-window mismatch — at least 20 cases).
- ASan/LSan clean over 1 000 create/run/close cycles; zero leaked native handles.
- No JNI local reference survives a native call frame (global-ref table with explicit release, per
  `CROSS_PLATFORM_COMPARISON.md` §3).
- Threading: the blocking-contract table (`architecture/threading-model.md` §4) is enforced — debug watchdog
  aborts when a call exceeds its declared class by 10×.

**Device measurements required:**
- Cold and warm `load` p50/p99 per (model, backend, thread configuration) on ≥ 3 SoC tiers. This is
  `final/OPEN_QUESTIONS.md` A1 and no runtime publishes a number.
- JNI and ObjC++ round-trip cost (A5) — currently NOT_FOUND in every official document.
- Whether `MethodMeta` reports the backend per delegate (E-RA-2), which decides if `RA04` can ever tell the
  truth about what ran.
- Buffer-lease behaviour under an async run followed by destroy (E-RA-4) — use-after-free is named the
  highest-risk defect class in the SDK.

**Deferrable:** Core ML / LiteRT adapters (M8/M10), runtime fallback `RA06`, dynamic shape `DC07`, plugin
loading of adapters (`RA02` is static-link only until a second adapter ships).

---

### M4 — Session and predictor leases

**Scope:** `SM01` Session Registry, `SM02` Lazy Loading (EXTEND), `SM03` Session Reuse, `SM07` Session Leases,
`SM11` Version Pinning, `SM13` Explicit Disposal, `SM14` Thread Safety. *(7 features)*

**Depends on:** M3.

**Work:** the pooled, leased session manager of `modules/04-session-management/DESIGN.md`: single-flight
load, lease/return, exclusive leases for stateful instances, `DRAINING` on close-during-run, and the
**fail-closed stale-lease rule** — a version bump mid-lease makes the next `run` throw, never silently mix
model versions. That rule exists because the prototype's T5 test failed on its first run
(`DESIGN.md` §9: `new_version: 0, loads: 1`) when a cached instance was reused after the artifact advanced.

**Exit gate:**
- Pool suite 8/8 (existing, real threads) plus: T5 stale-lease regression, 200 leases across 8 threads with
  `peak == cap`, `acquired == released == 200`, `in_use == 0`, no deadlock under a watchdog.
- Cancel mid-run returns the slot at the next chunk boundary; the cancelled instance is destroyed, not pooled
  (observed 0.2 ms cancel latency on host — host-only, not transferable).
- Thread-safety matrix: every operation in `DESIGN.md` §8 has a test, including `evict during acquire`
  (must skip slots with waiters or leases).

**Device measurements required:**
- Real session creation cost and memory per resident session. The prototype's factory sleeps 10–20 ms;
  a real ExecuTorch/Core ML session allocates device memory and changes the failure modes (OOM, driver reset,
  ANR-adjacent stall — `prototypes/session-pool/RESULTS.md` "What this does not prove").
- Behaviour under LMKD (Android) and jetsam (iOS) while sessions are live: is eviction before kill possible
  on each platform (Android yes, iOS no — `modules/08-resource-device-management/ANALYSIS.md` §4).
- Wake-up latency on big.LITTLE with a shared NPU queue.

**Deferrable:** `SM05` pooling *policy* knobs (pool is fixed-size in M4), `SM12` stateful sessions
(DELEGATE to Core ML `MLState`), `SM04`/`SM06`/`SM08`/`SM09`/`SM10` in M8.

---

### M5 — Scheduler and admission control (the moat)

**Scope:** `IO01` Global Inference Scheduler, `IO03` Priority Queues, `IO04` Worker Management, `IO05`
Concurrency Control, `IO07` Task Cancellation, `IO09` Backpressure, `IO13` Resource Admission Control,
`IO16` Scheduling Policies, `RM01` Device Capability Detection, `RM03` Memory Budgeting, `RM04` Memory
Pressure Handling, `RM05` Resource Eviction. *(12 features — v0.1 ends here.)*

**Depends on:** M4 (admission reserves bytes for sessions the pool creates).

**Work:**
- Budget derivation from normalised signals (`app_limit`, `native_ceiling`, headroom, thermal, low-power,
  trim level) with cascading derates, exactly as the fixed policy in `PROTOTYPE_SPEC.md` §3.
- Admission order: oversize reject → deadline feasibility → class cap → eviction scan with head-of-line
  bypass. Rejections carry a reason **and the blocking victim** (F3).
- Priority + aging as the default policy. `SJF` stays opt-in: it halves the median and destroys the tail
  (moderate p50 10.07 ms but p99 562.05 ms; saturated p99 3 298 ms —
  `prototypes/inference-scheduler/RESULTS.md`).
- Admission is a **correctness guard, not a speed trick**: with admission off, the prototype produced 76
  (moderate) and 70 (saturated) memory-budget overruns while p95 moved the *other* way. The mode must be an
  explicit config (`strict | best_effort`), never implicit.
- Platform signal plumbing: `onTrimMemory` levels (Android), `os_proc_available_memory` (iOS),
  thermal status + headroom, low-power mode. **iOS is predictive, Android is reactive** — iOS has no
  pre-death callback (`ANALYSIS.md` §4), so the policy must never grow into the advisory limit.

**Exit gate:**
- C++ admission core passes the M0 golden file unchanged; 100 000 randomized operations keep I1–I8.
- Scheduler: at ~1.1× offered load, priority+aging reduces interactive mean wait from 35.2 ms to 5.4 ms and
  SLO misses from 5.67% to 0.0% relative to FIFO (host simulation, rank-transferable only because the gap is
  far above the measured 5% noise floor).
- Admission on → 0 budget overruns across the full benchmark matrix; off → overruns reproduce (the negative
  control must fail, or the test proves nothing).
- Device-capability probe unit-tested against a frozen fixture per OS version; NNAPI is **one optional probe,
  never the backbone** (`ANALYSIS.md` §3).

**Device measurements required before this gate closes — this is the expensive one:**
1. **Does `committed ≤ budget` actually prevent jetsam (iOS) and LMK kills (Android)?** A single counter-example
   falsifies the predictive-budget design (`PROTOTYPE_SPEC.md` §7 falsifier 1). Measure kill correlation per
   device class, with `os_proc_available_memory` sampled against `MXBackgroundExitData` memory-limit counters.
2. **Declared arena vs resident footprint per runtime.** If ExecuTorch's arena upper bound exceeds resident
   pages by > 50%, byte accounting is too pessimistic and the policy must become page-based
   (`PROTOTYPE_SPEC.md` §7 falsifier 2).
3. **`onTrimMemory` delivery thread and latency.** If it arrives on the main thread with a tight budget, the
   report path must be lock-free and allocation-free (it is designed that way; the ≤ 2 ms bound is unmeasured).
4. **Thermal ladder usefulness**: sustained 10-minute load, correlate `getCurrentThermalStatus` /
   `thermalState` / `getThermalHeadroom` with realised latency. If the enum never precedes throttling, the
   ladder is decoration and must be re-derived from measurement.
5. **Headroom constant calibration.** 64 MB is a PROPOSED constant, not a measurement
   (`PROTOTYPE_SPEC.md` §2.1).

**Deferrable:** `IO06`/`IO08`/`IO15`/`IO18` (deadline, timeout, fairness, execution dependencies — M6);
`IO10`–`IO12` (dedup, coalescing, batching) and `IO14` (isolation) stay DEFER; `RM02` device classification
and `RM13`/`RM14` thermal/battery *monitoring* land in M9 — M5 only consumes the signals it needs.

---

### v0.1 release gate — "EdgeFlow Core"

All of the following must be true simultaneously; the release is blocked by any single one:

| # | Condition | Evidence produced |
|---|---|---|
| 1 | M0–M5 gates closed | CI run ids + device-lab report ids |
| 2 | ≥ 6 device classes in the lab matrix pass install → verify → activate → schedule → rollback | per-device report |
| 3 | No jetsam/LMK kill while `committed ≤ budget` on any lab device | device-lab trace |
| 4 | 72-hour soak on 2 devices with thermal cycling: zero crashes, zero unbounded memory growth | soak log |
| 5 | 3 design partners have integrated and can name a real OOM/crash their current code produces | partner notes (see R17: this is also a **business** gate) |
| 6 | Telemetry off by default and a schema test proving no raw-input field exists | `modules/12-observability-tooling/DESIGN.md` §7 test |

---

### M6 — Orchestrator: the model-call DAG *(first v0.2 milestone)*

**Scope:** `IO02` Task Registry, `IO06` Deadline Management, `IO08` Timeout Management, `IO15` Fairness,
`IO17` Deferred Execution (DELEGATE), `IO18` Execution Dependencies, and the self-owned DAG per
`ADR-0001`: `PE01` Pipeline Definition, `PE02` DAG Execution, `PE04` Sequential, `PE05` Parallel,
`PE09` Custom Operations, `PE10` Data Routing, `PE11` Subpipelines, `PE12` Pipeline Validation,
`PE15` Intermediate Results, `PE16` Execution Context, `SE04` Bounded Stream Queues. *(17 features)*

**Depends on:** M5.

**Work:** exactly one small DAG whose nodes are model invocations and pure transforms and whose edges carry
typed *model* values. No packet types, no timestamp bounds, no per-calculator lifecycle, no
`Calculator`-equivalent plugin ABI (`ADR-0001` decision 2). A MediaPipe adapter is the bridge for apps that
already own a media graph — a bridge, not a fork. Dependency resolution is `IO18`; **`PE03` and `PE14` are
removed as duplicates of `IO18`/`IO07`** (`coverage/scope_adjustments.csv`).

**Exit gate:**
- 1 000 randomly generated DAGs: cycles rejected before execution with a structured error; no deadlock under
  a watchdog; fan-out/fan-in accounting exact.
- Cancellation tree propagates to every node within 50 ms on host and no node completes after cancellation is
  observed (the Module 06 prototype already demonstrates 1–3 ms and "no post-cancel completions" —
  `ADR-0001` context).
- Deadline accuracy: p99 lateness ≤ 1 frame (16.6 ms) on host; misses counted, never silent.

**Device measurements:** cancellation propagation across the native boundary; deadline behaviour under
thermal throttling; whether the adapter boundary copies buffers (the zero-copy question in `ADR-0001`
consequences — if it copies, MediaPipe's GPU path is lost).

**Deferrable:** `PE06` conditional execution, `PE13` pipeline versioning (M10); dynamic batching (`IO12`)
stays deferred.

---

### M7 — Observability

**Scope:** `OT01` Structured Logging, `OT02` Inference Metrics, `OT03` Pipeline Tracing, `OT04` Scheduler
Metrics, `OT05` Model Loading Metrics, `OT08` Backend Diagnostics, `OT09` Error Reporting, `OT10` Telemetry
Export, `OT16` Debug Mode. *(9 features)*

**Depends on:** M6 (the span vocabulary is the stage enum).

**Work:** the schema in `modules/12-observability-tooling/DESIGN.md` §2–§5 — bounded spans, bucketed
percentile ladders (16.6 ms is a bucket boundary because it is one 60 Hz frame), attribute allowlist with a
cardinality budget enforced **at packaging time**, loss counters exported with every payload. Export is OTLP
only; there is no dashboard (`DIFFERENTIATION.md` §1: shipping a dashboard competes with a funded product).

**Exit gate:**
- Schema test rejects any attribute outside the allowlist; the banned-key list (`input_text`, `prompt`,
  `user_id`, `email`, `file_path`…) is enforced by construction, not by policy.
- A v0.1 session trace reproduces the admission decision *and* the eviction list end-to-end — this is the
  proof that the scheduler is observable, not just working.
- Exported payload validates against the OTLP schema; dropped-span counters are non-zero whenever the buffer
  overflows.

**Device measurements:** instrumentation cost when disabled ("one predictable branch") and enabled; A/B with
the same workload at the same thermal state; `fsync` stall count on the append path.

**Deferrable:** `OT06`, `OT07`, `OT11`, `OT12`, `OT15` (all P2/P3); any hosted UI.

---

### M8 — Contracts and predictor registry

**Scope:** `DC01`–`DC07`, `DC09`–`DC12` (11), `PM01`, `PM02`, `PM04`, `PM05`, `PM06`, `PM10`, `PM11`, `PM12`
(8), `RA02`, `RA04`, `RA07`, `RA08`, `RA09` (5), `SM04`, `SM05`, `SM06`, `SM08`, `SM09`, `SM10`, `SM12` (7).
*(31 features)*

**Depends on:** M6.

**Work:** a model I/O *manifest*, not a new tensor format (`DIFFERENTIATION.md` §3 — reuse existing
serialisation). `RA09` is gated on E-RA-1 (enumerate `runtime/core/error.h`, `litert_common.h`,
`MNN/ErrorCode.hpp`); `RA04` is DELEGATE plus a constraint layer because four runtimes give "backend priority"
four incompatible meanings.

**Exit gate:** schema round-trip and compatibility-matrix tests (`DC04`); predictor registry resolves by
`(model_id, version, variant, contract_version)`; error taxonomy maps every enumerated native code with the
vendor code preserved as a field; every `Capabilities` field defaults to UNKNOWN and is proven to do so.

**Device measurements:** whether `MethodMeta` exposes the backend per delegate; numerical equivalence of the
same model across ET-XNNPACK / LiteRT-CPU / MNN-CPU (E-RA-6); pool behaviour with real session cost.

**Deferrable:** `SM12` stateful sessions beyond Core ML `MLState`; `DC08` named I/O (P2, M10 list).

---

### M9 — Reliability, adaptive execution, resource signals

**Scope:** `PR01`–`PR12`, `PR15`–`PR20` (18), `AE01`, `AE03`, `AE04`, `AE07`, `AE08`, `AE10`, `AE11` (7),
`RM02`, `RM06`–`RM16` (12). *(37 features)*

**Depends on:** M8.

**Work:** the failure-mode table becomes code — every row in
`modules/11-production-reliability/FAILURE_MODES.md` §1 gets a detection signal, a recovery action and a
user-visible effect. The degradation ladder (`modules/09-adaptive-execution/DESIGN.md` §2) is a pure
`(signals, history) → Decision` function with hysteresis, so it is testable against recorded traces before any
device run. Adaptive steps 0–2 are engine-owned; 3–4 feature-owned; step 5 (remote fallback) never automatic.

**Exit gate:** every failure-mode row has a test; the degradation ladder is deterministic against recorded
traces; circuit breaker opens and closes on the documented windows; kill-switch is signed, monotonic,
TTL-bounded and **can only tighten** policy.

**Device measurements:** the entire reliability section is device-bound — kill/ANR/watchdog behaviour,
background revocation, process death mid-download, thermal-driven quality changes and whether users accept
them (`AE09` stays DEFER precisely because that acceptance is unknown).

---

### M10 — Platform surfaces

**Scope:** `MM04`, `MM07`, `MM12`, `MM13`, `MM15` (5), `RA06`, `RA10` (2), `SE01`–`SE03`, `SE08`–`SE12` (8),
`PE06`, `PE13` (2), `OT13`, `OT14` (2). *(19 features)*

**Depends on:** M9.

**Work:** model discovery/versioning/dependency/versioning extras; cross-runtime fallback and native resource
integration; sensor streaming behind the MediaPipe/CameraX/AAudio adapters (`SE11`/`SE12` are EXTEND — EdgeFlow
owns frame lifetime, sensor timestamps and format negotiation only); packaging CLI and validation tools, which
are also where the cardinality budget becomes a build-time failure.

**Exit gate:** packaging CLI refuses a manifest that violates the observability budget or the artifact schema;
logical-chain pipelines (`PE06`) validate before execution; camera/audio adapters drop frames at the source
with exact accounting (`SE05`/`SE06`/`SE07` stay demoted — they are media-graph policy,
`coverage/scope_adjustments.csv`).

---

## 4. The v0.1 cut, and everything that is not in it

### 4.1 What v0.1 is

**31 features: M1 (6) + M2 (4) + M3 (2) + M4 (7) + M5 (12).**

`MM01 MM02 MM03 MM05 MM06 MM11` · `MM08 MM09 MM10 MM14` · `RA01 RA03` ·
`SM01 SM02 SM03 SM07 SM11 SM13 SM14` · `IO01 IO03 IO04 IO05 IO07 IO09 IO13 IO16` ·
`RM01 RM03 RM04 RM05`

This is `DIFFERENTIATION.md` §4's three surfaces with the transport delegated: **manifest + signed registry,
one thin adapter, memory-budget scheduler.** The one-sentence positioning that survives the competitor matrix:
*"Every other SDK gives your app a model. EdgeFlow gives your app a memory budget, a scheduler, and a signed
artifact it can roll back."*

### 4.2 What is **not** in v0.1 — all 142 remaining features

| Milestone | Count | Feature IDs |
|---|---|---|
| M6 orchestrator | 17 | IO02, IO06, IO08, IO15, IO17, IO18, PE01, PE02, PE04, PE05, PE09, PE10, PE11, PE12, PE15, PE16, SE04 |
| M7 observability | 9 | OT01, OT02, OT03, OT04, OT05, OT08, OT09, OT10, OT16 |
| M8 contracts + predictor | 31 | DC01, DC02, DC03, DC04, DC05, DC06, DC07, DC09, DC10, DC11, DC12, PM01, PM02, PM04, PM05, PM06, PM10, PM11, PM12, RA02, RA04, RA07, RA08, RA09, SM04, SM05, SM06, SM08, SM09, SM10, SM12 |
| M9 reliability/adaptive/resource | 37 | PR01, PR02, PR03, PR04, PR05, PR06, PR07, PR08, PR09, PR10, PR11, PR12, PR15, PR16, PR17, PR18, PR19, PR20 (18), AE01, AE03, AE04, AE07, AE08, AE10, AE11 (7), RM02, RM06, RM07, RM08, RM09, RM10, RM11, RM12, RM13, RM14, RM15, RM16 (12) |
| M10 platform surfaces | 19 | MM04, MM07, MM12, MM13, MM15, RA06, RA10, SE01, SE02, SE03, SE08, SE09, SE10, SE11, SE12, PE06, PE13, OT13, OT14 |
| **Never scheduled** | 29 | RA05, PM03, PM08 (REMOVE); PM07, PM09, IO10, IO11, IO12, IO14, AE02, AE06, AE09, AE12, PR14 (DEFER); PE03, PE07, PE08, PE14, SE05, SE06, SE07, OT15 (demoted by ADR-0001, pending ADR acceptance); DC08, AE05, PR13, OT06, OT07, OT11, OT12 (P2/P3 "later") |
| **Total** | **173** | 31 shipped + 142 not shipped |

**Two honest notes on this table.** First, the 20 contested pipeline/streaming IDs are *already scheduled* —
10 of them in M6 (`PE01`, `PE02`, `PE04`, `PE05`, `PE09`, `PE10`, `PE11`, `PE12`, `PE15`, `PE16`) and 10 in M10
(`PE06`, `PE13`, `SE01`, `SE02`, `SE03`, `SE08`, `SE09`, `SE10`, `SE11`, `SE12`) — but only in the reduced form
`ADR-0001` allows: model-call DAG plus sensor adapters, no media graph. If the ADR is **rejected**, those
features expand to a general media engine, which pulls M6 earlier and grows it by roughly one engine-sized
workstream (**ESTIMATE +8–12 engineer-weeks**; basis: the Module 06 prototype is one week at *prototype*
quality and that is not product quality — no compiler-level work, no plugin ABI, no cross-platform parity).
Second, `PE03`, `PE07`, `PE08`, `PE14`, `SE05`, `SE06`, `SE07`, `OT15` are recorded in
`coverage/scope_adjustments.csv` as `PROPOSED_PENDING_ADR`; this roadmap treats them as out, and the ADR must
be accepted before that is binding.

---

## 5. Device lab requirements

No device exists in this project (`ENVIRONMENT.md`). The lab is not an optimisation; it is the only way five
of the six v0.1 gates can close.

### 5.1 Hardware matrix

| Class | Example spec (min) | Why this class | Unknowns it closes | Measurements to capture |
|---|---|---|---|---|
| **A-low** | 4 GB RAM, Android 12, entry MediaTek/Exynos, no NPU SDK | The class where an OOM is a user-visible crash, not a slowdown | LMK thresholds vs `committed`; trim-level delivery; low-tier thermal | jetsam/LMK kill rate, `onTrimMemory` level at kill, install time |
| **A-mid** | 8 GB, Snapdragon 7-series, Android 14 + 15 target | Mainstream; FGS `dataSync` 6 h cap applies | Background download resumption; thermal headroom usefulness | download resume points, thermal-state vs latency trace |
| **A-high** | 12 GB, Snapdragon 8-series, Android 15 | NPU present; QNN path | NPU memory opacity; QNN through a generic adapter (A6); GPU/NPU zero-copy | accelerator reservation estimate vs observed, backend actually used |
| **A-legacy** | 4 GB, Android 10 | Deprecated paths still in the field | NNAPI behaviour pre-deprecation; old WebView/JSI | probe results, capability table drift |
| **i-low** | A12-class, 3 GB (e.g. iPhone XR) | Smallest jetsam limit still supported | `os_proc_available_memory` accuracy vs jetsam; no pre-death callback | advisory limit vs actual kill point, MetricKit memory-limit exits |
| **i-mid** | A15, 4–6 GB | Mainstream iOS | Core ML specialization cost; ANE compile pause | first-prediction p50/p99, specialization cache hit rate |
| **i-high** | A17 Pro, 8 GB | Largest ANE budget | ANE allocation invisibility; whether GPU memory counts against the advisory limit | `os_proc_available_memory` before/after a GPU-heavy model |
| **Desktop/CI** | x86_64 Linux, 8 GB | Host parity for the golden traces | nothing device-specific | determinism diff only |

Minimum viable lab: A-low, A-mid, A-high, i-low, i-mid, i-high — six devices. **ESTIMATE** capex
$4 000–6 000 at 2026 street prices for used/refurbished mid-tier units; the two flagships dominate the cost.
That figure is a purchase estimate, not a measurement.

### 5.2 Instrumentation

| Platform | Tool | What it answers |
|---|---|---|
| Android | `adb`, logcat, `dumpsys meminfo`, `dumpsys thermalservice` | resident set, LMK kills, thermal level timeline |
| Android | Perfetto / Studio Memory Profiler | allocation attribution, native heap, GPU memory |
| Android | `simpleperf`, `Process.setThreadPriority` audit | thread placement, big-core occupancy |
| iOS | Instruments (Allocations, Metal, Time Profiler, Energy) | footprint, ANE/GPU use, energy per inference |
| iOS | MetricKit (`MXBackgroundExitData`, `MXMetricPayload`) | post-hoc memory-limit and CPU-limit exits |
| iOS | `os_signpost`, `os_proc_available_memory` sampling | pre-admission ceiling vs actual headroom |
| Both | Scripted 10-minute sustained workload, ambient-controlled room, no charging during thermal runs | thermal ladder validity |

### 5.3 Lab operating rules

1. **One variable at a time.** Thermal runs are screen-on, fixed brightness, airplane mode, no charging;
   otherwise the thermal trace is noise.
2. **Every number carries a device id and a run id.** `benchmarks/methodology.md` §1 already imposes this for
   host runs; the lab must extend it or the two datasets are not comparable.
3. **The host is the oracle for logic, the device for behaviour.** If a device disagrees with a golden trace,
   the trace is the bug, not the device.
4. **Power-cut and kill tests need a rig**, not a human pulling a cable at the right moment: an
   `adb`-scripted abrupt kill for Android and a restore-from-backup path for iOS.

---

## 6. Host-side CI

### 6.1 What runs today (verified in this repo)

| Stage | Command | Observed | Gate |
|---|---|---|---|
| Registry | `python3 -m unittest discover -s tests -v` in `prototypes/model-registry` | 11/11, 2.87 s | exit 0 |
| Session pool | same in `prototypes/session-pool` | 8/8, 0.85 s | exit 0 |
| Scheduler | same in `prototypes/inference-scheduler` | 11/11, 21.05 s | exit 0 |
| Streaming | same in `prototypes/streaming-executor` | 9/9, 1.30 s | exit 0 |
| Admission policy | `python3 admission_sim.py` in `modules/08-.../prototype` | exit 0, `ALL_INVARIANTS_HOLD=True` | exit 0 + golden diff |
| Archive hardening | `python3 -m unittest -v test_secure_extract` | 13/13 | exit 0 |
| Pipeline C++ | `edgeflow_pipe.cpp` build + run | `SUMMARY failures=0` | exit 0 |
| Harness | `python3 benchmarks/scripts/run_all.py` | writes `run_manifest_<UTC>.json` + logs | all steps exit 0 |

### 6.2 Pipeline design

```
PR (≤ 6 min)                    nightly                         weekly
├─ python suites ×4             ├─ full benchmark matrix        ├─ Android emulator smoke
├─ admission golden diff        ├─ publish percentiles + run id  ├─ iOS simulator smoke
├─ C++ core build + ctest       ├─ fuzz corpus (extract, manifest)└─ dependency/CVE scan
├─ schema validation (jsonschema)└─ long soak (1 h) on host
└─ binary-size budget check
```

**What CI must gate on:** exit codes, invariants, golden files, schema validity, binary size, fuzz corpus
survival. **What CI must never gate on:** absolute latency. `benchmarks/methodology.md` §2 measures run-to-run
variance at ~5% on this host; a gate on a 5%-noise number is a flaky test that teaches people to re-run.

**Deliberate non-gate:** TSAN until `edgeflow_pipe.cpp:286` is fixed (see M0 work item 2 — 17 warnings are
currently reported by `tsan.log`, all in the deliberate deadlock test's teardown). Fix or quarantine first;
then it becomes a gate, because the ring is the one place a data race is silent and fatal.

### 6.3 What CI cannot do (and must not pretend to)

- No NPU, no real thermal envelope, no LMKD/jetsam, no phone flash. `benchmarks/methodology.md` §4 lists these
  as the largest omissions; §5 lists what *does* transfer: relative policy rankings above the noise floor,
  logical correctness, and failure-mode discovery.
- An Android emulator catches JNI crashes and binding misuse. It cannot validate a memory budget, because
  emulator RAM is a host allocation and jetsam does not exist.
- The iOS simulator has no ANE. A Core ML test there proves the binding compiles, nothing more.

---

## 7. Release phases

| Phase | Contents | Entry criteria | What it may claim |
|---|---|---|---|
| **0.1.0-alpha** (internal) | M1–M3: signed registry + one runtime adapter | M0–M3 gates; 2 device classes | "install, verify, activate, roll back a signed model on Android and iOS" — no scheduling claim |
| **0.1.0-beta** (design partners) | + M4–M5 | v0.1 gate conditions 1, 2, 4; telemetry off by default | "a memory budget and a scheduler"; every budget number labelled an estimate |
| **0.1.0 GA** | v0.1 as scoped | all six v0.1 gate conditions, including 3 partners | the differentiation sentence, on ≥ 6 device classes |
| **0.2** | M6–M9 | M6/M7 gates + thermal validation on 3 classes | "multi-model orchestration under one budget" |
| **0.3** | M10 | packaging CLI + sensor adapters validated | "streaming and packaging", still OTLP-only |

**Kill criteria (from `DIFFERENTIATION.md` §5) apply to the roadmap, not just the product:** if Octomil
documents `setMemoryBudget`, if Play announces model-only updates, if ExecuTorch ships a model hub, or if
fewer than 3 teams can name an OOM caused by two resident models — the correct action is to stop at
0.1.0-alpha and re-scope, not to continue the milestone list.

---

## 8. What would reorder this plan

| Event | Reorder |
|---|---|
| `ADR-0001` rejected (own the full media graph) | M6 becomes two milestones and moves before M7; M10 splits; +8–12 engineer-weeks ESTIMATE |
| Octomil ships a device scheduler | M5 becomes table stakes: keep it, but move differentiation effort to M2 (integrity) and M7 (observability), and re-run the business case before v0.1 GA |
| First lab result falsifies predictive budgeting on iOS | M5 splits: Android-only scheduler in v0.1, iOS admission becomes advisory-only ("never grow into the limit") and the claim narrows |
| ExecuTorch adapter blocked by an unreadable `MethodMeta` backend field | `RA04` stays DELEGATE-only; backend truth-telling moves from v0.2 to indefinite, and telemetry's `backend` attribute becomes `unknown` for ET |
| A parser CVE in an accepted format | M2's format allowlist shrinks immediately; that is a config change, not a milestone change — which is the point of the allowlist |

---

## 9. Traceability

| Milestone | Features | Cumulative |
|---|---|---|
| M0 | 0 (defect closure) | 0 |
| M1 | 6 | 6 |
| M2 | 4 | 10 |
| M3 | 2 | 12 |
| M4 | 7 | 19 |
| M5 | 12 | **31 = v0.1** |
| M6 | 17 | 48 |
| M7 | 9 | 57 |
| M8 | 31 | 88 |
| M9 | 37 | 125 |
| M10 | 19 | 144 |
| Not scheduled | 29 | **173** |

Every one of the 173 IDs in `coverage/feature_coverage.csv` appears exactly once across §4.1 and §4.2. The
31 + 142 = 173 split was checked programmatically against the coverage matrix while this document was written:
142 distinct IDs appear in the §4.2 table, none of them overlaps the 31 v0.1 IDs, and no ID in the matrix is
missing from either list.
