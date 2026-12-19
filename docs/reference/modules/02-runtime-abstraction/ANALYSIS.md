# Module 02 — Runtime Abstraction: Analysis

Owner: runtime specialist (delegated). Date 2026-12-01. Scope: RA01–RA10.
Evidence base: 11 runtimes fetched from primary sources (`frameworks/*/README.md`), comparative matrix
(`frameworks/COMPARISON.md`), deep dives (`frameworks/EXECUTORCH_INTERNALS.md`,
`frameworks/LITERT_INTERNALS.md`). No device/emulator: **no on-device measurements exist**, so every
performance-flavoured claim is a design inference, not a measurement.

Evidence tags: **[C]** CONFIRMED · **[S]** STRONGLY_INFERRED · **[P]** POSSIBLE · **[U]** UNKNOWN ·
**[NF]** NOT_FOUND · **[PR]** PROPOSED (EdgeFlow design).

## 0. The finding that reorders the whole module

Six runtimes expose six incompatible lifecycle and capability models, and the word "backend priority"
means four different mechanisms (COMPARISON.md §2). Concretely:

- **ExecuTorch**: the delegate is decided *at export*; the `.pte` is backend-specialised
  (`backends-overview.md:5,9`) [C]. There is nothing to select at runtime except *which file to load*.
- **LiteRT**: accelerators are a **bitmask permission**, not an order (`litert_common.h:352-357`,
  `litert_options.h:164`) [C]; changing the mask forces `LiteRtCreateCompiledModel` again [C].
- **MNN**: a real per-session fallback field (`ScheduleConfig::backupType`) plus sub-graph `Path` [C].
- **ONNX Runtime**: ordered Execution Providers [S, source blocked].
- **Core ML**: an allow-list of compute units; no way to demand ANE (`MLComputeUnits` doc JSON) [C].
- **MediaPipe / ncnn / MLC / TVM**: no runtime backend-selection concept at all [C].

Therefore RA04/RA05 as written in the brief ("Backend Selection", "Backend Priority") cannot be
implemented as a generic ordered preference list. They must be reframed. That is the module's central
recommendation.

## RA01 — Runtime Adapter Interface

**Finding.** The union of operations across runtimes is small; the *semantics* diverge sharply.

| Operation | Exists everywhere? | Divergence |
|---|---|---|
| create/load | yes | ET: `Program::load_method` with caller allocator + backend options [C]; LiteRT: `LiteRtCreateCompiledModel` consuming options [C]; MNN: `createSession` [C]; Core ML: `MLModel.load` [C]; ncnn: `load_param`+`load_model` [C]; llama.cpp: model→context two-step [C] |
| warm-up | **no runtime has one** [NF] | ET delegate `init` and Core ML first-prediction do the work implicitly [C]/[S] |
| run | yes | ET sync; LiteRT sync+async; MediaPipe future; ncnn per-blob pull (`input`/`extract`) [C] |
| close | yes | ET destructor; LiteRT explicit destroy **plus buffer unregister** [C]; MNN `releaseSession` [C]; MediaPipe `close()` [C] |
| capability probe | rare | ET `is_available()` per backend [C]; nothing cross-runtime |

**Decision: BUILD** (thin, non-owning contract). Justification: nothing in the ecosystem provides a
cross-runtime interface, and every attempt to unify (RN ExecuTorch's hooks) hides capability detail.
Contract must expose, not hide: allowed accelerator set, allocator injection point (ET needs it),
backend options as opaque passthrough, buffer leases, and an explicit `warmup()` that EdgeFlow defines.

**Unresolved.** Whether `warmup()` should be part of the interface or a policy in Module 09 (adaptive
execution). ncnn's pull model (`extract` per blob) may need an escape hatch (`rawHandle()`).

## RA02 — Runtime Registry

**Finding.** Registration mechanisms differ in kind: ET registers `BackendInterface` by name at link time
(`interface.h:45`, out-of-tree backends) [C]; LiteRT dispatches to vendor accelerators via a
Compiler Plugin/Dispatch API (doc nav) [C]; MNN has a `MNNForwardType` enum [C]; ORT registers EPs [S].
No runtime offers a *cross-runtime* registry.

**Decision: BUILD** (small: id → factory + metadata + version), but **DEFER** plugin/dynamic-loading
until a second runtime is actually shipping. Version compatibility must be recorded per entry, because
TVM just moved `Module`/`PackedFunc` out of the repo (both headers 404) [C] and MLC has no releases at
all (404) [C] — a registry keyed on "latest" would silently break.

**Unresolved.** Static linking vs dynamic loading of runtime adapters (binary size vs flexibility);
Android ABI splits; iOS forbids dlopen of unsigned code — likely static-only on iOS [S].

## RA03 — Runtime Resolver

**Finding.** Resolution is *artifact → (runtime, backend, accel set)*, and the artifact is the hard
constraint. ET `.pte` is backend-specialised [C]; LiteRT `.tflite` is accelerator-agnostic but recompiles
per mask [C]; MNN `.mnn` allows runtime `backupType` [C]; GGUF/.onnx/.mnn are single-file but
runtime-specific [C].

**Decision: BUILD.** Algorithm (PROPOSED):

```
candidates = runtimes_that_accept(artifact.format)
  .filter(r => r.version_compatible(artifact.produced_by))
  .filter(r => artifact.required_accelerators ⊆ device.capabilities ∪ {cpu})
rank by: (a) explicit policy, (b) artifact.specialised_backend match, (c) device tier
if none: fail with CompatibilityError listing the missing capability per candidate
```
Two hard rules from evidence: (1) never re-encode an artifact at resolve time (that is compilation —
out of scope per §35); (2) when the artifact is backend-specialised (ET), resolution must *choose a
file*, and the registry must be able to hold several `.pte` variants of the same model [C]-driven.

**Unresolved.** Where "device tier" comes from (Module 08); whether resolution may fall back to a
bundled generic artifact (Module 01 overlap).

## RA04 — Backend Selection

**Finding.** Selection is owned by the runtime in 9/11 cases; EdgeFlow can only *constrain* it.
ET: fixed at export [C]. LiteRT: mask [C]. Core ML: allow-list [C]. MNN: `type` + `backupType` [C].
MediaPipe: none at all [C] — yet it reaches GPU/NPU [S]. That last data point is decisive: **capability
outcomes do not require exposing backend control**, so an API that forces users to pick backends is a
design choice, not a necessity.

**Decision: DELEGATE** (runtime selects) **+ EXTEND** a thin constraint layer: EdgeFlow passes
`allowed_accelerators` and reads back `observed_accelerators`. Anything finer is runtime-specific and
must go through `backend_options` passthrough [C] rather than a generic enum.

**Unresolved.** How to observe what actually ran on LiteRT/ET after the fact (LiteRT exposes no
"which accelerator executed" getter in the C header inspected [NF]; ET `MethodMeta` gives backend names
per delegate [S]). This is a real gap → experiment.

## RA05 — Backend Priority

**Finding.** Four incompatible meanings (COMPARISON.md §2). A unified ordered list is unrepresentable:
LiteRT's mask has no order [C]; Core ML's enum is a set [C]; ET's order is at export [C]; only MNN
(`backupType`) and ORT (EP list) have true ordered preference [C]/[S].

**Decision: REMOVE** as a standalone feature; **MERGE** its intent into RA04 as
`preferred_order?: Accelerator[]` that is documented as *advisory* and honoured only where the runtime
supports ordering (MNN/ORT), with a capability flag `supports_ordered_preference` in RA07. Do not ship a
field that silently does nothing on 4 runtimes.

**Unresolved.** Whether advisory ordering is worth exposing at all vs. dropping entirely in v1 (my
recommendation: drop in v1, add when a second ordered runtime is integrated).

## RA06 — Runtime Fallback

**Finding.** Two distinct fallbacks exist and they are constantly conflated:
1. **Intra-model, op-level** — MNN `backupType` [C]; ET's compile-time CPU fallback for unpartitioned ops
   [C]; LiteRT CPU fallback for unsupported accelerator ops [S].
2. **Cross-runtime, whole-model** — "this device can't run ET-CoreML, use the LiteRT build" — **no
   runtime implements this**; it is EdgeFlow's actual value-add.

**Decision: EXTEND.** Implement level 2 only (resolve a different artifact/runtime), and *expose* level 1
as a per-runtime capability rather than reimplementing it. Critical constraint: fallback must be
**decided before load**, because LiteRT recompiles and ET cannot switch delegate after load [C]. A
"retry on another backend after a failed run" path is only valid for runtimes with runtime fallback
(MNN) — and even there it costs a session rebuild.

**Unresolved.** Cost of fallback (recompile latency on LiteRT unknown, unmeasured) [U]; whether
numerical equivalence across runtimes is testable (Module 03 overlap; quantised vs fp32 outputs differ).

## RA07 — Capability Discovery

**Finding.** The only runtime-level probe in scope is ET's `BackendInterface::is_available()`
(`interface.h:52`) [C]. LiteRT exposes an accelerator *set* the caller allowed, not what the device can
do [C]. MNN's README precision matrix uses letter grades per backend×precision (A/B/C/S) [C] — a static
matrix, not a runtime probe. Nobody reports "this device supports fp16 Vulkan with 4 GB free".

**Decision: BUILD** (this is a differentiator, and cheap). Two layers:
- **Static** (shipped table): runtime × version × platform × accelerator support, seeded from vendor
  docs and the runtimes' own matrices.
- **Dynamic** (probe once per process, cached): OS version, SoC, Vulkan/OpenCL availability, ET
  `is_available()`, LiteRT accelerator creation success (note: **NPU creation must be serialised** [C]).

**Unresolved.** Probing must not be expensive (creating an NPU context to test support is a real cost
[U]); probe results must be cached and invalidated on thermal/memory pressure (Module 08).

## RA08 — Compatibility Validation

**Finding.** Every failure mode observed is a *pre-run* failure: backend not in artifact (ET) [C],
accelerator unsupported (LiteRT) [C], op unsupported by delegate (ncnn fails at load) [S], version drift
(TVM 404s, MLC no releases) [C]. None of these need a live model to detect — they need metadata.

**Decision: BUILD.** Validate `(artifact, runtime, device, options)` before any native allocation, and
return a *structured* result (per-check pass/fail + reason), because RA06 needs the reason to choose a
fallback. Must include: format match, runtime version window, accelerator subset, quantisation-type
support, dynamic-shape requirement vs runtime support (MNN yes [C], ET no [NF], others [U]).

**Unresolved.** Where the metadata comes from for runtimes that don't self-describe (ET `.pte` has
method metadata [S] but does it record the backend? `MethodMeta` likely does — experiment).

## RA09 — Runtime Error Mapping

**Finding.** Five incompatible error domains: `executorch::runtime::Error` (enum, `ET_NODISCARD`) [C],
`LiteRtStatus` (`kLiteRtStatusErrorInvalidArgument`, …) [C], `MNN::ErrorCode` [C], ncnn `int` returns
[C], Core ML Swift `throws` [C]. None of the enum bodies were fully read here (bounded gap).

**Decision: BUILD** (a mapping table + a small taxonomy: `Unsupported`, `ResourceExhausted`,
`InvalidArgument`, `DeviceLost`, `Internal`, `Cancelled`). Must preserve the native code as a field —
EdgeFlow must never swallow a vendor code, because the fallback decision depends on it.

**Unresolved → EXPERIMENT_REQUIRED.** Enum bodies for ET/LiteRT/MNN not yet enumerated; the mapping
cannot be written without them. Also unknown: whether any runtime reports "device lost" (ANE reset,
GPU context loss) as a distinct status [U].

## RA10 — Native Resource Integration

**Finding.** Ownership is inverted in exactly one runtime and that one is the most important:
ET **requires** a caller-supplied `MemoryManager` (`program.h:161`) [C]. LiteRT hands back owned handles
plus a **buffer lease protocol** (register/unregister, "must not be called concurrently with other
functions on the same compiled_model", `litert_c_compiled_model.h:442-452`) [C]. MNN/llama.cpp/ncnn are
plain-object ownership [S].

**Decision: EXTEND** (wrap, never replace). Rules (PROPOSED, evidence-driven):
1. Every native handle gets an EdgeFlow lease with an explicit owner thread.
2. `close()` must be able to (a) destroy handles, (b) unregister buffers, (c) wait for in-flight async
   runs — LiteRT requires all three [C].
3. Never call `close()` concurrently with `run()` on the same object (LiteRT states this; assume it
   everywhere) [C]/[S].
4. Allocator injection is a first-class adapter option (ET) [C], not a global setting.

**Unresolved → EXPERIMENT_REQUIRED.** Buffer-lease semantics under async runs are untested here (no
device); use-after-free on teardown is the highest-risk defect class in the whole SDK.

## Cross-cutting: what the adapter contract should look like (PROPOSED)

```ts
interface RuntimeAdapter {
  readonly id: string;            // "executorch" | "litert" | "coreml" | ...
  readonly version: string;
  capabilities(): Capabilities;   // static + probed, cached (RA07)
  validate(a: ArtifactRef, d: DeviceFacts, o: LoadOptions): ValidationReport; // RA08, no native calls
  load(a: ArtifactRef, o: LoadOptions): Promise<Session>;   // allocator + backend options passthrough
  warmup?(s: Session, iterations: number): Promise<void>;    // EdgeFlow-defined; not a runtime API
  run(s: Session, io: TensorBindings, signal?: AbortSignal): Promise<TensorBindings>;
  close(s: Session): Promise<void>;                          // must drain async + unregister buffers
  rawHandle?(s: Session): unknown;                           // ncnn blob pull, ET Method escape hatch
}
```
`Capabilities` must carry: `allowedAccelerators`, `observedAccelerators`, `supportsFallback`,
`supportsOrderedPreference`, `supportsDynamicShape`, `supportsAsync`, `quantizationTypes`,
`maxTensorRank` — every field has a documented UNKNOWN default rather than a guessed `true`.

## Experiment backlog (blocked: no device)

| ID | Experiment | Blocks |
|---|---|---|
| E-RA-1 | Read `runtime/core/error.h`, `litert_common.h` status enum, `MNN/ErrorCode.hpp` and write the full mapping table | RA09 |
| E-RA-2 | Confirm whether ET `MethodMeta` reports backend names per delegate (inspect `method_meta.h` + a real `.pte`) | RA04, RA08 |
| E-RA-3 | LiteRT: does changing `HwAcceleratorSet` require full recompile? Measure on Android | RA06 cost |
| E-RA-4 | Buffer lease under `RunCompiledModelAsync` + destroy → use-after-free? (ASan on device) | RA10 |
| E-RA-5 | ncnn Vulkan: op-unsupported failure happens at load or first `extract`? | RA06 |
| E-RA-6 | Numerical equivalence of the same model across ET-XNNPACK / LiteRT-CPU / MNN-CPU | Module 03 |

## Decisions summary

| Feature | Decision | Priority | Confidence in decision |
|---|---|---|---|
| RA01 Adapter Interface | BUILD | P0 | STRONGLY_INFERRED |
| RA02 Runtime Registry | BUILD (defer plugin loading) | P1 | STRONGLY_INFERRED |
| RA03 Runtime Resolver | BUILD | P0 | STRONGLY_INFERRED |
| RA04 Backend Selection | DELEGATE + thin constraint layer | P1 | CONFIRMED (divergence verified) |
| RA05 Backend Priority | REMOVE (merge into RA04 as advisory) | — | CONFIRMED (four incompatible meanings) |
| RA06 Runtime Fallback | EXTEND (cross-runtime only) | P2 | STRONGLY_INFERRED |
| RA07 Capability Discovery | BUILD | P1 | STRONGLY_INFERRED |
| RA08 Compatibility Validation | BUILD | P1 | STRONGLY_INFERRED |
| RA09 Runtime Error Mapping | BUILD | P1 | POSSIBLE (enums unread) |
| RA10 Native Resource Integration | EXTEND | P2 | PROPOSED (rules untested) |
