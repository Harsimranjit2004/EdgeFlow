# api-design.md — the developer surface (PROPOSED)

Status: **PROPOSED**, not implemented. Everything here is designed to lower onto the `ef_*` C ABI in
§2, which is the only surface with a stability guarantee. Language surfaces are facades; if a facade
cannot be expressed as a sequence of `ef_*` calls in this document, it is not part of the API.

Companions: `platform-integration.md` §3 (ABI rules), `package-architecture.md` §4 (ABI stability
policy), `threading-model.md` §4 (blocking classes), `component-architecture.md` §4 (handles).

---

## 1. Principles

1. **One concept per handle, and only four concepts.** `ef_engine`, `ef_catalog`, `ef_predictor`,
   `ef_pipeline`, plus `ef_run` (in-flight work) and `ef_buf` (bytes). `ef_stream` exists for continuous
   graphs and lands with streaming (v0.2), not in the v0.1 surface. No `Session`, no `Runtime`, no
   `Device`, no `TensorPool` — each is internal or a value object.
2. **Async by default, sync only when cheap.** Anything that may touch bytes or a disk is asynchronous
   and returns a run/operation handle. Getters are synchronous and bounded (≤ 100 µs).
3. **Errors are values with codes, not exceptions with prose.** `ef_status` is the transport class;
   `ef_error.code` is the fine-grained code; `native_code` preserves the vendor's number.
4. **Every call states its copy count and its blocking class** in the header, and the binding generator
   refuses to emit a sync facade for a blocking call.
5. **Nothing is implicit.** No auto-download on `run`, no auto-retry beyond one documented case, no
   silent fallback to another model, no hidden thread hop the caller cannot observe.
6. **The four facades are semantically identical.** A Kotlin user and a TS user get the same states,
   the same codes, the same ordering guarantees. Differences are limited to idiom (suspend vs promise)
   and to what the platform can physically do (direct buffers).

---

## 2. The canonical surface: `ef_*` C ABI (v1 subset)

Headers shipped: `include/edgeflow/ef_core.h`, `ef_catalog.h`, `ef_predictor.h`, `ef_pipeline.h`,
`ef_run.h`, `ef_obs.h`, `ef_types.h`, `ef_adapter.h` (SPI, for adapter authors only).
`EF_API` marks exports; symbols are versioned (`ef_engine_create@@EF_1`).

### 2.1 Engine and catalog

```c
uint32_t ef_abi_version(void);                     /* == EF_ABI_VERSION */

typedef struct ef_engine_config {
  uint32_t struct_size, struct_version;
  uint32_t max_sessions;          /* budget-bounded; 0 = derive from device class */
  const char* storage_root;       /* app-private dir; NULL = ask PlatformServices */
  uint32_t flags;                 /* EF_FLAG_DEBUG_TELEMETRY | EF_FLAG_NO_NETWORK */
} ef_engine_config;

EF_API ef_status ef_engine_create(const ef_engine_config*, ef_engine** out);   /* ≤ 1 ms, no I/O */
EF_API ef_status ef_engine_start(ef_engine*, const ef_host_services*, const ef_start_options*);
EF_API void      ef_engine_destroy(ef_engine*);                                /* drains; EF_BLOCK_IO */
EF_API ef_status ef_engine_catalog(ef_engine*, ef_catalog** out);              /* borrowed view */

typedef struct ef_install_request {
  uint32_t struct_size, struct_version;
  const char* model_id;
  const char* variant;            /* NULL = resolve from device profile */
  const char* manifest_json;      /* NULL = fetch catalogue */
  uint32_t flags;                 /* EF_INSTALL_VERIFY_ONLY | EF_INSTALL_ALLOW_CELLULAR */
} ef_install_request;

EF_API ef_status ef_catalog_install(ef_catalog*, const ef_install_request*, ef_install_op**);
EF_API ef_status ef_catalog_activate(ef_catalog*, const ef_activation*, uint32_t* out_generation);
EF_API ef_status ef_catalog_state(ef_catalog*, const char* model_id, ef_model_state*);
EF_API ef_status ef_model_prefetch(ef_catalog*, const char* model_id, const char* variant); /* load, no run */
```

`ef_model_prefetch` is the ABI form of `threading-model.md`'s `ef_model_load`: it ensures the model is
installed **and** an instance is warm. It never downloads (returns `EF_E_NOT_FOUND` if absent) — the
mission's offline-first rule made explicit.

### 2.2 Predictors

```c
typedef struct ef_provider_binding { const char* name; ef_provider_fn fn; void* ctx; } ef_provider_binding;

typedef struct ef_predictor_spec {
  uint32_t struct_size, struct_version;
  const char* id;
  const char* model_id;
  uint8_t  version_policy;        /* EF_VER_CURRENT | EF_VER_PINNED | EF_VER_AT_LEAST */
  uint32_t pinned_version;
  const ef_provider_binding* providers; uint32_t provider_count;
  uint8_t  missing_feature_policy; /* EF_MISSING_FAIL | EF_MISSING_DEFAULT */
  uint32_t deadline_ms;            /* 0 = caller decides per call */
} ef_predictor_spec;

EF_API ef_status ef_predictor_create(ef_engine*, const ef_predictor_spec*, ef_predictor**);
EF_API ef_status ef_predictor_warm(ef_predictor*);        /* schema + instance; idempotent */
EF_API ef_status ef_predictor_predict(ef_predictor*, const ef_input_set*, const ef_call_opts*, ef_run**);
EF_API ef_status ef_predictor_schema(ef_predictor*, ef_schema_view*);
```

### 2.3 Pipelines and runs

```c
typedef struct ef_tensor_item { const char* name; ef_tensor_desc desc; } ef_tensor_item;

typedef struct ef_input_set {
  uint32_t struct_size, struct_version;
  const ef_tensor_item* items; uint32_t count;      /* borrowed for the duration of the call */
} ef_input_set;

typedef struct ef_output_set {
  uint32_t struct_size, struct_version;
  ef_tensor_item* items; uint32_t count, capacity;  /* caller-owned; release each buf once */
} ef_output_set;

typedef struct ef_graph_desc {
  uint32_t struct_size, struct_version;
  const char* graph_id; uint32_t graph_version;
  const char* const* node_specs; uint32_t node_count;   /* op name, version, config JSON */
  const ef_edge_desc* edges; uint32_t edge_count;
} ef_graph_desc;

EF_API ef_status ef_pipeline_compile(ef_engine*, const ef_graph_desc*, ef_pipeline**);  /* validates */
EF_API ef_status ef_pipeline_run(ef_pipeline*, const ef_input_set*, const ef_call_opts*, ef_run**);

typedef struct ef_call_opts {
  uint32_t struct_size, struct_version;
  uint32_t deadline_ms;           /* 0 = none */
  uint8_t  priority;              /* EF_PRIO_INTERACTIVE | FOREGROUND | BACKGROUND */
  uint8_t  result_mode;           /* EF_RESULT_COPY | EF_RESULT_POOLED (caller must release) */
  const char* traceparent;        /* optional W3C context; NULL = new trace */
} ef_call_opts;

EF_API ef_status ef_run_poll(ef_run*, ef_run_state*, ef_error*);        /* non-blocking */
EF_API ef_status ef_run_wait(ef_run*, uint32_t timeout_ms);             /* never T-UI / T-JS */
EF_API ef_status ef_run_result(ef_run*, ef_output_set*);
EF_API ef_status ef_run_cancel(ef_run*);                                /* ≤ 50 µs, no wait */
EF_API void      ef_run_release(ef_run*);
```

### 2.4 Observation

```c
EF_API ef_status ef_stats_snapshot(ef_engine*, ef_stats*);              /* ≤ 100 µs, lock-free */
EF_API ef_status ef_events_poll(ef_engine*, ef_event*, uint32_t max, uint32_t* out_n);
EF_API ef_status ef_trace_export(ef_engine*, const char* trace_id, ef_buf* out_json);
EF_API ef_status ef_resource_pressure_report(ef_engine*, ef_pressure_event);  /* host → core */
```

### 2.5 Reconciliation with `threading-model.md` §4

That table is the *blocking-class acceptance contract* and remains normative for thread rules. Three
names in it are sketches that this document narrows:

| In `threading-model.md` | In v1 | Why |
|---|---|---|
| `ef_session_open` / `ef_session_run` / `ef_session_close` | not exported; replaced by `ef_predictor_predict` → `ef_run` | there is no public session object (`component-architecture.md` §6.6); a session is an internal instance+lease |
| `ef_model_load` | `ef_model_prefetch` | same operation, named for what it guarantees (no download) |
| `ef_session_try_admit` | not exported | admission is internal to C5/C10; exposing it invites callers to make admission decisions |
| `ef_model_compile` | **removed from v1** | compilation is not in scope (§35); if a runtime offers an ahead-of-time compile, it is an adapter concern behind `ef_model_prefetch` |

---

## 3. Error taxonomy

Three layers, because collapsing them produces either a useless `INVALID_ARG` or a 200-code enum nobody
maps correctly.

```
ef_status (transport class, 10 values)   → what kind of failure
ef_error.code (operational code)         → what happened, stable, documented
ef_error.native_code (vendor)            → what the runtime said, never interpreted
```

### 3.1 `ef_status`

| Value | Meaning | Retryable by SDK? |
|---|---|---|
| `EF_OK` | success | — |
| `EF_ERR_INVALID_ARG` | caller passed something malformed (struct size, handle type, enum) | no |
| `EF_ERR_CLOSED` | handle used after release/close | no (bug) |
| `EF_ERR_BUSY` | engine draining, or a non-reentrant operation in progress | by the caller |
| `EF_ERR_UNSUPPORTED` | this device/runtime cannot do it | no |
| `EF_ERR_RESOURCE` | budget, pool, disk, or memory exhausted | sometimes |
| `EF_ERR_IO` | storage or network failure | yes, per code |
| `EF_ERR_DEADLINE` | deadline exceeded | no (result absent) |
| `EF_ERR_CANCELLED` | cancelled | no |
| `EF_ERR_INTERNAL` | invariant violated | no; report |

### 3.2 `ef_error.code` — the operational set

The 24 PR01 codes are adopted as-is (`NOT_FOUND`, `OFFLINE`, `TIMEOUT`, `CORRUPT_RESPONSE`,
`SIZE_MISMATCH`, `PATH_TRAVERSAL`, `LINK_MEMBER`, `DUPLICATE_NAME`, `ENTRY_COUNT_EXCEEDED`,
`EXPANSION_LIMIT_EXCEEDED`, `COMPRESSION_RATIO_EXCEEDED`, `DIGEST_MISMATCH`, `SIGNATURE_INVALID`,
`MANIFEST_EXPIRED`, `ROLLBACK_BLOCKED`, `UNSUPPORTED_FORMAT`, `UNSUPPORTED_OPERATOR`,
`SESSION_UNSUPPORTED`, `DEADLINE_EXCEEDED`, `CANCELLED`, `RESOURCE_EXHAUSTED`, `POLICY_VIOLATION`,
`INTERNAL`, `NATIVE_CRASH_SUSPECTED`), each with exactly one retryability verdict.

**Gap found while writing this document, and its proposed fix.** PR01 covers *operations*, but eleven
contract-validator codes (`E_DTYPE`, `E_RANK`, `E_DIM`, `E_CONSTRAINT`, `E_SYMBOL_CONFLICT`,
`E_SHORT_BUFFER`, `E_ARITY`, `E_UNKNOWN_METHOD`, plus the session layer's `StaleLease`, `PoolExhausted`,
`ConcurrentInvoke`) have no home. Mapping them all to `EF_ERR_INVALID_ARG`/`POLICY_VIOLATION` would erase
the only information a developer needs. **PROPOSED (needs an ADR):** a `VALIDATION` code family —
`INPUT_DTYPE`, `INPUT_RANK`, `INPUT_DIM`, `INPUT_CONSTRAINT`, `INPUT_SYMBOL_CONFLICT`,
`INPUT_SHORT_BUFFER`, `INPUT_ARITY`, `UNKNOWN_METHOD`, `STALE_VERSION`, `POOL_EXHAUSTED`,
`CONCURRENT_INVOKE` — all `NOT_RETRYABLE` except `POOL_EXHAUSTED` and `STALE_VERSION` (retry once at the
new version for `current` policy).

### 3.3 Mapping the module vocabularies onto it

| Module-local name | `ef_error.code` | `ef_status` |
|---|---|---|
| `ArtifactMissing` (M04) | `NOT_FOUND` | `EF_ERR_RESOURCE` |
| `RuntimeUnavailable` (M04) | `SESSION_UNSUPPORTED` | `EF_ERR_UNSUPPORTED` |
| `LoadFailed` (M04) | `UNSUPPORTED_FORMAT` / `CORRUPT_RESPONSE` / `INTERNAL` (from `native_code`) | `EF_ERR_RESOURCE` |
| `PoolExhausted` (M04) | `POOL_EXHAUSTED` | `EF_ERR_RESOURCE` |
| `StaleLease` (M04) | `STALE_VERSION` | `EF_ERR_BUSY` |
| `Cancelled`, `Timeout` (M04) | `CANCELLED`, `DEADLINE_EXCEEDED` | `EF_ERR_CANCELLED` / `EF_ERR_DEADLINE` |
| `EF_ADMIT_*` (M08) | `RESOURCE_EXHAUSTED` + `ef_error.detail.admit_status` | `EF_ERR_RESOURCE` |
| `E_*` validator (M03) | `INPUT_*` family (§3.2) | `EF_ERR_INVALID_ARG` |
| `ConfigurationError` (M05) | `POLICY_VIOLATION` | `EF_ERR_INVALID_ARG` |

Rule: **no module may invent a code that is not in one of these tables.** A new code is a schema change
with a documentation and test obligation, not a string literal.

---

## 4. Language surfaces

### 4.1 Kotlin (Android)

```kotlin
val engine = EdgeFlow.create(context, EngineConfig(maxSessions = 4, allowCellular = false))
engine.lifecycle.drain()                       // idempotent

val catalog = engine.catalog
catalog.install(InstallRequest(modelId = "com.acme.face.embed",
                               variant = "android.arm64-v8a.qnn.int8"))
catalog.activate(Activation(modelId = "com.acme.face.embed", scope = "default"))

val predictor = engine.predictors.create(
    PredictorSpec(id = "feed_affinity",
                  model = ModelRef("com.acme.face.embed", VersionPolicy.Current),
                  features = listOf(ProviderBinding("dwell_ms") { ctx -> ctx["dwell_ms"] }))
)
predictor.warm()                               // suspend; schema + instance

val result: PredictionResult = predictor.predict(
    PredictionRequest(deadline = 16.ms, context = mapOf("dwell_ms" to 1240L))
)
result.artifactVersion                          // always present; absent in every surveyed runtime API
```

- `install`, `activate`, `warm`, `predict` are `suspend`; `stats()`, `state(modelId)` are plain calls.
- `predict` returns a result, but internally it is `ef_predictor_predict` + `ef_run_wait` on a
  `Dispatchers.Default` thread — the binding does the hop, and it *never* does it on the main thread.
- Errors are `EdgeFlowException(code: ErrorCode, message: String, nativeCode: Int?)`; `ErrorCode` is an
  enum generated from the C header, so an unknown code cannot be constructed in Kotlin.
- Callbacks (`engine.events`) are delivered on the main `Looper` by the binding, never by the core.

### 4.2 Swift (iOS)

```swift
let engine = try EdgeFlow.engine(EngineConfig(maxSessions: 4))
try await engine.catalog.install(modelID: "com.acme.face.embed",
                                 variant: "ios.arm64.coreml.fp16")
try await engine.catalog.activate(modelID: "com.acme.face.embed", scope: "default")

let predictor = try engine.predictors.create(
    PredictorSpec(id: "feed_affinity",
                  model: .init("com.acme.face.embed", policy: .current),
                  features: [.init("dwell_ms") { ctx in ctx["dwell_ms"] }])
)
try await predictor.warm()
let result = try await predictor.predict(.init(deadline: .milliseconds(16),
                                              context: ["dwell_ms": 1240]))
for await event in engine.events { /* AsyncSequence, main-actor delivered */ }
```

- `async`/`await` and `AsyncSequence`; `throws EdgeFlowError` with the same enum.
- No `NSException` crosses the shim: ObjC++ catches and converts to `EF_ERR_HOST_FATAL`.
- The Swift overlay is ~4 types; it owns no native memory beyond `ef_*` handle wrappers whose `deinit`
  releases.

### 4.3 C++ (optional consumer)

```cpp
#include <edgeflow/ef_core.h>        // C only; no C++ headers ship

ef_engine* eng = nullptr;
ef_engine_config cfg{sizeof cfg, 1, 4, nullptr, 0};
if (ef_engine_create(&cfg, &eng) != EF_OK) return fail(ef_last_error());
```

C++ consumers use the C API directly via the prefab package. There is no C++ wrapper class shipping in
v1 — a wrapper would be a second API to version, and the C API is ergonomic enough with `struct_size`
initialisation.

### 4.4 JavaScript / TypeScript (React Native)

```ts
import { EdgeFlow } from '@edgeflow/react-native';

const engine = await EdgeFlow.createEngine({ maxSessions: 4 });

await engine.catalog.install({ modelId: 'com.acme.face.embed',
                               variant: 'android.arm64-v8a.qnn.int8' });
await engine.catalog.activate({ modelId: 'com.acme.face.embed', scope: 'default' });

const predictor = await engine.predictors.create({
  id: 'feed_affinity',
  model: { modelId: 'com.acme.face.embed', versionPolicy: 'current' },
  features: [{ name: 'dwell_ms', provider: 'static' }],
});
await predictor.warm();

const result = await predictor.predict({ features: { dwell_ms: 1240 }, deadlineMs: 16 });
console.log(result.artifactVersion);

const pipeline = await engine.pipelines.compile(GRAPH_JSON);
const run = await pipeline.run({ frame: frameBuffer }, { deadlineMs: 33, priority: 'interactive' });
const out = await run.result();          // { tensors: Record<string, TensorView>, traceId }
```

- Every call returns a `Promise`; the C++ TurboModule holds the `ef_*` handle and forwards. No
  `invokeSync` is used except for bounded getters (`engine.stats()`), which is the only sync path and is
  documented as such.
- `frameBuffer` is an `ArrayBuffer`; the binding uses external ownership where the adapter accepts it and
  copies otherwise — **one copy at the JS boundary is the documented default** (`data-plane.md` §4).
- Tensor results are `TensorView` objects backed by a pooled `ef_buf`; `view.release()` is explicit, or
  `run.dispose()` releases all views. The GC is not allowed to decide when native memory dies.
- Errors reject with `EdgeFlowError extends Error` carrying `code`, `nativeCode`, `runId`.

---

## 5. Worked example: register, warm, run a pipeline, observe

The four steps a real feature performs. TS is shown because it is the noisiest boundary; the Kotlin and
Swift versions are byte-for-byte equivalent in behaviour (§4.1–4.2).

### Step 1 — register a model (control plane)

```ts
const model = await engine.catalog.install({
  modelId: 'com.acme.detector.mobile',
  variant: 'android.arm64-v8a.gpu.int8',
  manifest: manifestJson,        // optional; omit to use the signed catalogue
});
// model: { modelId, version, variant, digest, state: 'INSTALLED' | 'FAILED', error?: ErrorCode }

await engine.catalog.activate({ modelId: 'com.acme.detector.mobile', scope: 'camera.default' });
// generation: 7   ← monotonic per scope; printed on every span so a trace can be read later
```

Lowers to `ef_catalog_install` (async op, progress via `engine.events`) then `ef_catalog_activate`.
Failure modes: `SIGNATURE_INVALID`, `DIGEST_MISMATCH`, `MANIFEST_EXPIRED`, `ROLLBACK_BLOCKED`,
`UNSUPPORTED_FORMAT`, `RESOURCE_EXHAUSTED` — all before any bytes are used, all with the staging
directory removed.

### Step 2 — warm a predictor (control plane → data plane boundary)

```ts
const detector = await engine.predictors.create({
  id: 'face_detector',
  model: { modelId: 'com.acme.detector.mobile', versionPolicy: 'current' },
  features: [{ name: 'frame', provider: 'borrowed' }],
  missingFeaturePolicy: 'fail',
});
await detector.warm();   // resolves schema at v7, loads one instance; idempotent
```

`warm()` is the difference between a first-call p99 of "load + schema + inference" and "inference".
It is idempotent and cheap to call at app start; it **never** triggers a download.

### Step 3 — run a pipeline (data plane)

```ts
const pipe = await engine.pipelines.compile({
  graphId: 'face.pipeline', graphVersion: 3,
  nodes: [
    { id: 'resize',   op: 'image.resize', config: { w: 224, h: 224 } },
    { id: 'detect',   op: 'model.invoke', config: { modelId: 'com.acme.detector.mobile' } },
    { id: 'topk',     op: 'detect.topk',  config: { k: 5 } },
  ],
  edges: [ ['resize.out', 'detect.frame'], ['detect.boxes', 'topk.boxes'] ],
});

const run = await pipe.run({ frame: cameraBuffer }, { deadlineMs: 33, priority: 'interactive' });
const { tensors, traceId } = await run.result();
if (run.status === 'deadline_exceeded') { /* frame dropped; counted, not logged per frame */ }
```

C equivalent for the same call — this is the coherence check for the whole document:

```c
ef_pipeline* pipe = NULL;
ef_pipeline_compile(eng, &graph, &pipe);                  /* once */
ef_input_set in = { .struct_size = sizeof in, .struct_version = 1,
                    .items = &frame_item, .count = 1 };
ef_call_opts  o  = { .struct_size = sizeof o,  .struct_version = 1,
                    .deadline_ms = 33, .priority = EF_PRIO_INTERACTIVE,
                    .result_mode = EF_RESULT_COPY };
ef_run* run = NULL;
ef_status st = ef_pipeline_run(pipe, &in, &o, &run);
ef_run_wait(run, 33);                                     /* off T-UI/T-JS */
ef_output_set out = {0};
ef_run_result(run, &out);   /* out.items[i].buf owned by caller; release exactly once */
ef_run_release(run);
```

### Step 4 — observe

```ts
const stats = engine.stats();          // sync, ≤ 100 µs: loads, hits, evictions, quarantines, drops
const trace = await engine.observability.trace(traceId);
// trace.spans: [{ name: 'pipeline.run' }, { name: 'stage.preprocess' }, { name: 'stage.infer',
//                attrs: { backend: 'gpu', model.id: 'com.acme.detector.mobile', queue.depth: '1-2' } }]
const cfg = trace.configHash;          // which config was live for this run
```

Span names are a closed enum; attributes are allowlisted and bucketed; there is no field for input data
(`modules/12-observability-tooling/DESIGN.md` §7). Telemetry is off until the app opts in, and
`engine.observability.reset()` deletes buffers, spans, high-water marks and the rollout salt.

---

## 6. What we deliberately do not expose

Each of these was proposed by at least one module. Each is refused for a stated reason, and the reason is
the interesting part.

| Not exposed | Why | Where the alternative lives |
|---|---|---|
| **Backend / delegate selection** (`pick GPU`) | four incompatible mechanisms across eleven runtimes; a single ordered list silently means nothing on four of them (`ADR-0202`) | `allowedAccelerators` constraint + `observedAccelerators` read-back, on the install request and the stats |
| **Thread pool size / worker count** | an app that tunes threads will fight the scheduler and the OS; the knob that matters is concurrency class | `maxSessions` + priority classes; C11 adjusts within the cap |
| **Session / instance handles** | recreates the runtime object this SDK exists to manage; invites use-after-free | `ef_run` + leases acquired internally |
| **Raw tensor pointers across the language boundary** | unsound in every managed runtime; the JS GC would free what the GPU is reading | `ef_buf` with an explicit owner, or a copy |
| **Operator-level tracing / per-op timing** | volume explodes, privacy surface grows, and runtimes do not report it uniformly | stage-level spans with a fixed histogram ladder |
| **Model weights access (read/write)** | not a model editor; touching weights invalidates digests and signatures | none — by design |
| **Arbitrary attributes / custom span names / free-text logs** | the cardinality budget and the privacy rules are enforced by the schema, not by policy documents | counters and histograms with a fixed schema |
| **Network fetch inside `run`** | a 40 MB download triggered by a UI action is a product bug; offline-first is a principle | explicit `catalog.install` |
| **Retry policy knobs on `run`** | retry semantics differ per code; a boolean would be wrong for half of them | each code has one retryability verdict; `retry {}` helpers ship in the facades |
| **Direct SQLite / file paths / `dlopen`** | internal state is not an API; a caller reading the DB will pin a schema we must then support forever | `catalog.state()`, `edgeflow-inspect` CLI for diagnostics |
| **Remote/cloud inference** | privacy and cost; requires credentials and a transport EdgeFlow should not own | app-side, with `AE12` deferred |
| **Compilation / ahead-of-time specialization** | §35; it is a compiler, and the runtimes already ship one | adapter-internal, behind `ef_model_prefetch` |

Two things *are* exposed that a narrower SDK would hide, and they are the product's differentiation:

- **`artifactVersion` and `configHash` on every result and span.** No surveyed runtime API tells you
  which model version produced a result; without it, a regression is unfalsifiable.
- **Admission and drop counters as first-class stats.** The scheduler's decisions are auditable, which is
  what makes "why was my frame late" answerable.

---

## 7. Versioning and deprecation

| Surface | Guarantee | Mechanism |
|---|---|---|
| `ef_*` C ABI | stable across minor versions | `ef_abi_version()` + per-struct `struct_size`/`struct_version`; additive only; removals require a major bump and a new soname |
| `ef_error.code` values | never reused, never renumbered | append-only enum; unknown codes surface as `INTERNAL` + the raw number in `native_code` |
| Kotlin / Swift facades | source-compatible within a major | thin wrappers; `@Deprecated`/`@available(*, deprecated)` retained for one major |
| TS/Dart | semver per package | types generated from the C header where possible |
| Adapter SPI | versioned separately (`EF_ADAPTER_SPI`) | core refuses a mismatched adapter at registration (`EF_ERR_ADAPTER_VERSION`) |

**Deprecation rule:** a new field is added to a config struct, never to a function signature. That single
rule is what makes the struct-size negotiation worth having; a signature change is a soname change, which
is a store-release event, not a patch.

---

## 8. Developer-facing consequences we accept

- **More concepts than a wrapper.** `install` / `activate` / `warm` / `run` is four steps; a wrapper has
  one. The four steps exist because each has a different failure mode and a different latency class, and
  collapsing them is how SDKs end up downloading on the main thread.
- **Explicit release in JS.** `TensorView.release()` is a wart; the alternative is native memory freed by
  a GC heuristic, which is how use-after-free bugs reach production in RN libraries.
- **No backend control.** Some users will ask for "force GPU". The honest answer is a constraint plus a
  read-back, and a doc page explaining why forcing a delegate is not a thing on ExecuTorch.
- **Codes, not messages.** `EdgeFlowException` carries a code and a message that is generated at read
  time from the code + fields. There is no localisable free text at write time, because that is how user
  data ends up in logs.
