# control-plane.md — manifests, activation, configuration and policy

Status: **PROPOSED**. The control plane is everything that decides *what may run*; the data plane
(`data-plane.md`) is everything that *does* run. The split is load-bearing: control-plane operations may
be slow, may block, and may fail loudly; data-plane operations must be bounded, cancellable and silent
about failure beyond a code.

---

## 1. What belongs to which plane

| Control plane (may block, may be slow, never on the hot path) | Data plane (bounded, cancellable, per-request) |
|---|---|
| manifest parse, signature verify, digest, extract, install | tensor validation, feature assembly, inference, postprocess |
| activation / rollback (pointer + generation) | run scheduling, queueing, deadline enforcement |
| config fetch / validate / two-phase apply | ring push/pop, packet routing |
| kill-switch apply | buffer allocation from pools |
| device profile + capability probe | stream rate limiting (knob change is control; enforcement is data) |
| runtime resolution (`artifact → runtime`) | adapter load/run/close |
| predictor registration, schema resolution | per-request feature resolution |
| pipeline compile + validate | pipeline execution |
| policy decisions (degradation level, concurrency target) | enforcement of those knobs |

The test for "which plane is this?" is not "is it slow" but **"can it change the meaning of an
in-flight run?"** If yes, control plane, and it must be applied at a boundary (never mid-run). If no, it
is data plane and must be safe on every thread.

---

## 2. The control-plane operations

### 2.1 Publish (developer + CI, off-device)

```
edgeflow-pack model.pte --contract contract.json --variant android.arm64-v8a.qnn.int8
  1. canonicalise manifest JSON (RFC 8785) and compute its sha256
  2. digest every artifact (per-file sha256, optional chunk root)
  3. cardinality + ban-list check on attributes the app declares
  4. sign with the targets key (CI HSM); attach sigstore provenance to the *release record*
  5. emit deterministic zip + size report
```

The device never verifies sigstore: a transparency-log inclusion proof needs a trusted time and a log
key, which is a server check ("was this built from this commit"), not a device check ("was this signed
by a key I trust"). Split recorded in `modules/11-production-reliability/DESIGN.md` §1.

### 2.2 Discover

The catalogue is a signed index (`latest.json`) of manifests plus their digests. Discovery is
**optional and cacheable**: an app that ships manifests in its bundle never contacts it, and a device
that has the manifest can install from a CDN URL with no catalogue fetch.

### 2.3 Install (the verification chain, in this order)

| Step | Check | Rejects | Where |
|---|---|---|---|
| 1 | transport bound (`Content-Length ≤ size`, abort after `size`) | endless-data | C1 downloader |
| 2 | chunk digests (Merkle-style, resume-friendly) | truncation, mid-file corruption | C2 |
| 3 | whole-file digest | any byte change | C2 |
| 4 | manifest signature + threshold on distinct `keyid`s | forgery | C2 |
| 5 | freshness: `expires` in future, `version` ≥ high-water mark, `rollback_epoch` ≥ local | replay, freeze, unauthorised downgrade | C2 |
| 6 | compatibility predicate: engine+version window, ABI, RAM, accelerator, app version, contract version | install-then-fail-at-load | C1 (using C3) |
| 7 | path safety: relative, no `..`, no escape after `realpath` (inode-based) | zip-slip | C2 |
| 8 | archive hardening: two passes, entry count/size/ratio caps, no links, no duplicate names | bombs, traversal, symlink attacks | C2 |
| 9 | TOCTOU: `fstat` before/after hashing on **one fd**, `renameat` from that fd's directory | swap-after-verify | C2 |

Order matters and is normative: cheap rejections first (1, 2, 4), destructive ones never reached (9).
Every failure removes the staging directory and leaves the destination untouched — a tested property,
not an intention (13/13 archive tests, 11/11 registry tests).

### 2.4 Activate

```
BEGIN IMMEDIATE
  UPDATE activation SET version_id = :new, previous_version_id = :old WHERE scope = :scope
  (trigger bumps generation)
  INSERT INTO audit(...)
COMMIT
```

- **Scope** is `default` or a pipeline id: two features can pin different versions of the same model
  without fighting over one pointer.
- **Generation** is what readers use to detect that the pointer moved between two reads without a
  second query. `acquire()` returns `(version_id, generation, lease)`.
- **In-flight work is never disturbed**: a live lease pins the bytes it loaded, so activation changes
  only the *next* acquisition (`lifecycle-model.md` §4).
- **Rollback** is activation of a previous version, gated by a signed `rollback_auth` row with a
  strictly increasing epoch — that is what lets a rollback be authorised once without reopening the
  replay hole TUF closes by forbidding the move entirely.

### 2.5 Configure

Precedence (lowest → highest): **bundled defaults → remote document → experiment assignment →
developer override (debug builds only) → kill switch (restriction only)**.

Two phases, always:

```
fetch    → validate(schema, version > applied_version, not expired, signature) → stage
activate → swap the effective-config pointer atomically; record config_hash
```

A failed *validation* keeps the previous config and emits `CONFIG_REJECTED`; a failed *fetch* changes
nothing. Offline start applies the last-known-good document from disk before any network attempt — the
outage path is the normal path.

`config_hash` is stamped on every span, so a bug report can be interpreted against the exact policy
that was live.

### 2.6 Kill switch

A signed directive, separate key id from config (a leaked config key must not be able to disable
features). Rules, each tied to an attack:

| Rule | Attack |
|---|---|
| `seq` strictly greater than the last applied | replay |
| reject if `expires_at` in the past; on expiry revert to the last-known-good config | permanent brick |
| every action must *restrict* unless it carries `break_glass` signed by a second key | attacker-forced broadening |
| cached and applied from disk at start with no network | offline first-run after an incident |
| per-capability granularity, never "disable EdgeFlow" | blast radius |

### 2.7 Rollout

Bucket = `sha256(install_id ‖ model_id ‖ salt) mod 1000`, stable per install, non-identifying, and not
joinable across apps because the salt rotates per release. Stages 1% → 10% → 50% → 100%, each gated on
**on-device** counters (load-failure rate, warm-up failures, p95 inference vs baseline) with hysteresis
(two consecutive windows) and automatic pointer restore. Thresholds are knobs to be measured.

### 2.8 Device profile and capability (facts, not policy)

The profile is control-plane data with **per-field provenance** (`measured` / `reported_by_os` /
`estimated` / `unknown`). `null` is a legal value and means "not observable" — `0` would be a lie that
breaks budget arithmetic. `signals` (thermal, pressure, background) are never cached; iOS documents its
memory ceiling as volatile and says not to cache it.

### 2.9 Runtime resolution

```
candidates = runtimes_accepting(artifact.format)
             ∩ version_compatible(artifact.produced_by, adapter.version)
             ∩ {r : artifact.required_accelerators ⊆ device.capabilities ∪ {cpu}}
rank by (explicit policy, artifact.specialised_backend match, device class)
```

Two hard rules: **never re-encode an artifact at resolve time** (that is compilation, §35), and
**fallback is decided before load** (LiteRT recompiles; ExecuTorch cannot switch delegate after load).
When the artifact is backend-specialised (`.pte`), resolution chooses a *file* — which is why the
registry holds N variants of one model.

### 2.10 Compile-time preparation

Two things are prepared once and then treated as immutable:

- **Pipeline plan**: validation (structural → types → resources → temporal → determinism) and
  materialisation of topological order, dependency counters and edge handles. A bad graph fails at
  `ef_pipeline_compile`, never at 3 a.m. on a user's device.
- **Predictor schema**: resolved at construction (one short lease, `get_feature_list` or the contract),
  cached by artifact version, validated against the declared providers. A misspelled feature provider is
  a startup error, not a production `FAILURE_FEATURE_NOT_FOUND`.

---

## 3. Single writer per fact (control-plane view)

| Fact | Writer | Persisted | Read by |
|---|---|---|---|
| manifest set | C1 (install) | SQLite + blobs | C1, C4, C6 |
| active version + generation | C1 (activation) | SQLite | C1, C6, C0 |
| trust verdict | C2 | audit row | C1 |
| contract | C3 (parse) | artifact (digest-addressed) | C6, C8 |
| effective config | C2 | `effective-<hash>.json` | all |
| kill-switch seq | C2 | disk | C2 |
| device profile | C10 | cache keyed by `(os, soc, abi, limit bucket)` | C5, C7, C8, C11 |
| degradation level | C11 (decides) / C0 (applies) | memory | C5, C7, C10 |
| pipeline plan | C8 | memory, content-hashed | C7 |
| predictor spec | C6 | memory (+ app-defined) | C6 |

No row has two writers. This is what makes crash recovery a repair rather than a guess: at start-up,
exactly one component reconciles each fact against the disk.

---

## 4. Crash and restart behaviour

| Kill point | On-disk state | Recovery (C1 start-up scan) |
|---|---|---|
| during download | partial `.part` | truncate to `bytes_done`, resume with `Range` + `If-Range` |
| after download, before verify | full `.part` | re-verify digest (idempotent) |
| after verify, before rename | verified `.part` | rename → `STAGED` |
| after blob rename, before dir fsync | blob may vanish | missing blob → back to `DOWNLOADING` |
| after `version_files` commit, before `INSTALLED` | rows + bytes | idempotent transition |
| during activation transaction | old pointer | transaction rollback; old version serves |
| after activation commit, before in-memory refresh | new pointer | readers re-read `generation` on next acquire |
| during eviction unlink | row or blob may be gone | reconcile: row without blob → `EVICTED` |

The invariant that makes this a repair: **a version is usable iff `state ∈ {INSTALLED, ACTIVE,
SUPERSEDED}` and every `version_files` row has a blob whose size matches** (stat only; re-hash only if
size or mtime differ).

---

## 5. Latency and threading classes for control-plane operations

| Operation | Blocking class | Thread | Note |
|---|---|---|---|
| config apply | `EF_BLOCK_BOUNDED_US(500)` | caller (typically `T-CTRL`) | pointer swap only; validation happened before |
| `ef_catalog_state` (read manifest + sizes) | IO-class on a miss, ≤ 100 µs when cached | `T-IO` | `ef_model_prefetch` is the async form |
| `ef_model_prefetch` (open, mmap, load) | IO-class | `T-IO` | always async, always cancellable |
| admission (internal `try_admit`) | ≤ 500 µs, allocation-free | any | O(#sessions), default cap 32 |
| activation | may fsync (SQLite `synchronous=FULL`) | `T-IO` or `T-CTRL`, never UI | writes are rare, durability wins |
| rollback | same as activation | same | gated by a signed record |

**No control-plane operation may run on `T-UI`/`T-JS` if it can touch bytes or the disk.** The one
exception is config apply, which is a pointer swap over an already-validated document.

---

## 6. What the control plane deliberately cannot do

- **Cannot change a decision that a run already made.** No mid-run variant switch, no config change that
  alters an in-flight graph, no concurrency change that shrinks a pool below its leases.
- **Cannot loosen a publisher's limits.** Extraction caps are client-side config; a manifest may tighten
  them, never loosen them.
- **Cannot be triggered by inference.** A missing model surfaces an error; it does not silently download.
  (Downloads are explicit, app-visible operations; a `run` that needs 40 MB of mobile data on a user's
  phone is a product bug, not a fallback.)
- **Cannot fail open.** An invalid config keeps the previous one; an expired kill switch reverts to the
  last good config; a failed verification installs nothing. There is no path where a failure enables
  something that was disabled.
