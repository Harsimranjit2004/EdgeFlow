# MODULE 05 — PREDICTOR MANAGEMENT: PROPOSED DESIGN

**PROPOSED** throughout (mission §30). Grounded in the CONFIRMED Instagram/Odin path and the
runtime constraints in Module 04; no part is an existing implementation.

Companion: `../04-session-management/DESIGN.md` (instances/leases), Module 02 (runtime adapter).

---

## 1. Identity and versioning

Three distinct identities, deliberately not collapsed:

| Identity | Shape | Lifetime | Owner |
|---|---|---|---|
| `PredictorID` | developer-chosen string, unique per registry (`"feed_affinity_v3"`) | registry lifetime | app (PM01) |
| `ModelRef` | `(artifact_id, version_policy)` | spec lifetime | Module 01 (artifacts) |
| `ArtifactVersion` | integer/opaque, resolved at load | lease lifetime | Module 01 |

Rationale from evidence: Instagram derives its *cache key* as `{name}_{version}_{asset}`
(CONFIRMED, `rea_model_loader_analysis.md:159-176`) and injects the descriptor at construction —
i.e. model identity is data, predictor identity is a call-site fact. EdgeFlow keeps both, and adds
the missing link: **a predictor records which `ArtifactVersion` each result came from** (PM05),
because unlike Instagram's process-lifetime predictors, EdgeFlow instances are evictable and
replaceable.

`VersionPolicy` values:

- `pinned(version)` — reproducibility, used by tests and A/B probes.
- `current` — follow the active artifact (default).
- `atLeast(version)` — feature-gated rollout; refuse to run older.

A predictor never holds a `current`-policy instance across an artifact swap: Module 04 fails the
lease with `StaleLease` and the predictor re-acquires. That is the *replacement-on-update* rule in
one line.

---

## 2. Registry, spec, factory

```
PredictorSpec {
  id: PredictorID
  model: ModelRef
  featureProviders: [ProviderBinding]      // name → provider, ordered
  missingFeaturePolicy: .fail | .default(value)
  deadline: Duration?
  output: OutputSpec                       // names, dtypes, count — validated against model metadata
  metadataKeys: [String]                   // what to stamp on each result
}

PredictorRegistry {
  register(spec) throws DuplicateID | UnknownModel
  spec(for: PredictorID) -> PredictorSpec?
  all -> [PredictorSpec]
}

PredictorFactory {
  make(spec, instanceManager, runtime, providers) -> Predictor    // throws SchemaUnavailable
}
```

Construction sequence (once per predictor, not per request):

```
factory.make(spec)
  ├─ registry/artifact check: model exists? version policy satisfiable?
  ├─ acquire a short lease → SchemaResolver
  │     ├─ if runtime exposes model methods: execute("get_feature_list")  ← Instagram's mechanism
  │     └─ else: read schema from model metadata (Module 03 contract)
  ├─ validate every spec.featureProviders name ∈ schema.required ∪ schema.optional
  │     └─ unknown provider name → ConfigurationError at construction, not at first call
  ├─ cache schema under key (artifact_id, artifact_version)
  └─ return immutable Predictor { spec, schemaKey, providers }
```

The schema cache is keyed by **artifact version** — this is the defect found in the production
code (a plain field, never invalidated, `rea_model_loader_analysis.md:190-200`, CONFIRMED) and the
fix costs one dictionary lookup.

Why validate at construction: a missing or misspelled provider otherwise surfaces as
`FAILURE_FEATURE_NOT_FOUND` at prediction time — Instagram's own error string, CONFIRMED — i.e.
in production, on a user's device. Move it to developer time wherever possible.

---

## 3. Feature-source binding and model-owned schema

Binding is by name into the model's declared schema, not by position:

```
Predictor.predict(request)
  context = PredictionContext(request, session)
  features = {}
  for binding in spec.featureProviders:            // ordered, but order must not matter
      group = binding.provider.provide(context)    // FeatureGroup: [name: FeatureValue]
      for (name, value) in group:
          if name in features && features[name] != value → FeatureConflict
          features[name] = value
  missing = schema.required - features.keys
  if missing: → MissingFeatures(missing)   (or fill defaults per policy)
  tensor = encode(features, schema)        // column order = schema order, not insertion order
  result = lease.run(tensor, deadline)
```

Three rules taken straight from the evidence:

1. **Column order comes from the schema**, not from the provider order. Instagram builds
   `float[examples × features]` using the model-returned feature list and `FeatureData.A03:Type`
   ordinals (CONFIRMED) — a positional bug here silently permutes every feature.
2. **Duplicate names with differing values are an error**, matching Instagram's
   `FAILURE_FEATURE_ID_CONFLICT` (CONFIRMED string). Silent last-writer-wins is how two providers
   disagree for a year before anyone notices.
3. **Type coercion is declared per feature**, not inferred. Instagram's `Type` ordinal switch
   (0/1/2 → long/double/float, else 0.0f) is a silent-default behaviour EdgeFlow should not copy:
   unknown type → `UnsupportedFeatureType`.

EdgeFlow provides only two built-in providers (`StaticValues`, `Closure`) plus a `Composite`; all
storage backends stay app-side (§35).

---

## 4. Warm-up strategy

Two distinct warm-ups, both idempotent, both cheap to call from app start:

| Level | Call | Does |
|---|---|---|
| Instance | `manager.prewarm([model])` | force native load (Module 04 SM06) |
| Predictor | `predictor.prewarm()` | ensure schema resolved **and** instance loaded |

`predictor.prewarm()` must resolve the schema, because the first `predict()` otherwise pays one
extra native invocation (`get_feature_list`) before the first real inference — the "two-execution
first call" problem noted in ANALYSIS §4.4. Evidence that this is the shape of the production
problem: Instagram's warm-up `I9N` deliberately loads only, and its feature-list fetch is
deferred to `GwB` under double-checked locking — meaning the first prediction after warm-up still
eats `get_feature_list` plus tensor construction.

Recommended ordering at app start (PROPOSED, not measured): registry freeze → `prewarm()` for
predictors whose models are already downloaded (never trigger a download here) → defer the rest to
first use or to an idle slice.

---

## 5. Replacement on update

```
artifact v1 → v2 published (Module 01 activates)
  ├─ in-flight lease(v1)          → allowed to finish (pin honoured), then result stamped v1
  ├─ idle instance(v1)            → destroyed at next acquire (Module 04 I1)
  ├─ schema cache(v1)             → kept (a rollback needs it) but never served for v2
  └─ next predict                 → acquire(v2) → load → resolve schema(v2) → validate providers
                                     └─ provider name no longer in schema → ConfigurationError (loud)
```

The dangerous case is a *silent* schema change (same names, different order or types). Mitigation:
store `(artifact_version → schema_hash)` and refuse to reuse a compiled encoder across hashes.
Whether to also fail the whole predictor when the schema hash changes but names match is left open
(§7) — failing loudly is safer, but breaks hot updates that add an optional feature.

---

## 6. API sketch (PROPOSED)

```swift
struct PredictionRequest {
    var deadline: Deadline?
    var context: [String: Any]        // request-scoped values for providers
    var traceID: String?
}

struct PredictionResult {
    let outputs: [Tensor]
    let predictorID: PredictorID
    let artifactVersion: ArtifactVersion   // absent in every surveyed runtime API
    let featureCount: Int
    let latency: Duration { get }          // resolving vs running split
    let failure: PredictionFailure?
}

enum PredictionFailure: Error {
    case missingFeatures([String])
    case featureConflict(name: String)
    case unsupportedFeatureType(name: String)
    case schemaUnavailable(ArtifactVersion)
    case stalePredictor(held: ArtifactVersion, current: ArtifactVersion)
    case cancelled, timedOut
    case inference(RuntimeError)          // Module 02 taxonomy
}

final class Predictor {                    // immutable after construction
    let id: PredictorID
    func predict(_ request: PredictionRequest) async throws -> PredictionResult
    func prewarm() async                             // schema + instance
    var schema: FeatureSchema { get }
}
```

Notes: `predict` is `async` but performs no scheduling of its own (Module 08/07 own executors);
`artifactVersion` on the result is the one addition over Instagram's `CasperPredictionMetadata`
(which has `device_feature_count` and `failure_reason` but no version — CONFIRMED).

---

## 7. Open questions

1. Schema-hash change with identical names: fail the predictor, or proceed and log? (Leaning:
   proceed for *added optional* features, fail for reordered/retyped.)
2. Should `predict()` auto-retry once on `StaleLease` by re-acquiring at the new version? (Leaning:
   yes for `current` policy, never for `pinned`.)
3. Is a "predictor group" (several predictors sharing one feature resolution pass) worth it?
   Instagram resolves a `List` of examples through one `GwB` call — batching at the *model* level,
   not the predictor level. Deferred to Module 07.
4. Where does `OutputSpec` validation live — construction (needs a dry run) or first call? A dry
   run costs one inference at startup; skipping it defers shape errors to production.
