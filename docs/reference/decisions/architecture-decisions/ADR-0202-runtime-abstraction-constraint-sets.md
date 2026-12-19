# ADR-0202 — Runtime Abstraction: constraint sets, not ordered backends

- **Status:** Proposed (draft)
- **Date:** 2026-12-01
- **Module:** 02 — Runtime Abstraction (RA01–RA10)
- **Deciders:** runtime specialist (author), architecture review (pending)
- **Evidence:** `frameworks/COMPARISON.md`, `frameworks/*/README.md`, `modules/02-runtime-abstraction/ANALYSIS.md`

## Context

EdgeFlow proposes a common interface over ExecuTorch, LiteRT, Core ML, ONNX Runtime, MNN, ncnn, TVM,
MLC LLM, llama.cpp and MediaPipe. Primary-source inspection (11 runtimes, 2026-12-01) shows that the
two features the brief names "Backend Selection" (RA04) and "Backend Priority" (RA05) do not describe a
single mechanism:

- **ExecuTorch** decides the delegate at *export*; the `.pte` is backend-specialised and unsupported ops
  are already partitioned to a CPU fallback (`docs/source/backends-overview.md:5,9`).
- **LiteRT** takes an accelerator **bitmask** (`kLiteRtHwAcceleratorCpu|Gpu|Npu|WebNn`,
  `litert/c/litert_common.h:352-357`) and recompiles at `LiteRtCreateCompiledModel`
  (`litert/c/litert_compiled_model.h:60`).
- **Core ML** takes an allow-list (`MLComputeUnits`: `cpuOnly`, `cpuAndGPU`, `cpuAndNeuralEngine`,
  `all`) with no way to demand the Neural Engine (Apple doc JSON, HTTP 200).
- **MNN** is the only mobile runtime here with a real per-session fallback field
  (`ScheduleConfig::backupType`, `include/MNN/Interpreter.hpp:64`).
- **ONNX Runtime** uses an ordered Execution Provider list (STRONGLY_INFERRED; source blocked, HTTP 404).
- **MediaPipe, ncnn, MLC LLM, TVM** have no runtime backend-selection concept at all — MediaPipe still
  reaches GPU/NPU, proving that user-facing backend control is optional for good outcomes.

A single `backendPriority: [gpu, npu, cpu]` field would therefore silently mean nothing on four of eleven
runtimes, and would mean the wrong thing on two more.

## Decision

1. **Remove RA05 (Backend Priority) as a standalone feature.** Its intent is merged into RA04 as an
   optional, explicitly *advisory* `preferredOrder`, exposed only when the adapter reports
   `supportsOrderedPreference === true` (currently MNN and ORT). Ship v1 without the field.
2. **Model backend intent as two sets, not a list:** `allowedAccelerators` (input constraint) and
   `observedAccelerators` (post-load truth). Ordering, where it exists, is a runtime-specific detail
   passed through `backendOptions`.
3. **Backend selection is DELEGATE.** EdgeFlow constrains and observes; it does not select a delegate.
4. **The adapter contract is `validate → load → warmup? → run → close`**, where `validate` is pure
   metadata (no native allocation) so that fallback (RA06) can be decided before any expensive load.
5. **`close()` must drain async work and unregister native buffers.** LiteRT documents that buffer
   unregister "must not be called concurrently with other functions on the same `compiled_model`"
   (`litert_c_compiled_model.h:450-452`); the contract must make that ordering explicit rather than
   leave it to adapter discipline.
6. **Allocator injection is part of `LoadOptions`**, because ExecuTorch *requires* a caller-supplied
   `MemoryManager` (`runtime/executor/program.h:159-165`). An adapter that cannot accept an allocator
   cannot support ExecuTorch on constrained devices.

## Consequences

**Positive**
- No API surface that silently no-ops on 4/11 runtimes.
- Fallback becomes decidable before load (the only point where it is cheap and safe).
- Capability reporting becomes honest (`observedAccelerators` is a required output), which is the
  differentiator against RN ExecuTorch, which advertises "XNNPACK, Core ML, MLX, Vulkan, QNN" as a
  flat list (`README.md:51`) without a per-device matrix.

**Negative / costs**
- Callers migrating from "pick GPU" mental models must learn `allowedAccelerators`. Docs burden.
- `observedAccelerators` requires per-runtime work that is partly UNKNOWN today: LiteRT exposes no
  "which accelerator ran" getter in the C header inspected; ET needs `MethodMeta` verification.
- Removing ordered priority means EdgeFlow cannot express "prefer NPU, then GPU" on LiteRT/Core ML —
  which those runtimes cannot honour anyway.

## Alternatives considered

| Alternative | Why rejected |
|---|---|
| Keep RA05 as an ordered list, document it as best-effort | A best-effort ordered list is indistinguishable from a lie when 4 runtimes ignore it; and on LiteRT the mask is consumed at compile time, so "order" cannot be repaired at run time. |
| Expose a per-runtime opaque `backendConfig` only | Loses cross-runtime capability queries (RA07/RA08) — the actual product value. |
| Adopt ExecuTorch's model (delegate fixed per artifact) universally | Wrong for LiteRT/MNN/ORT, and would force re-export of every model per device, which contradicts model-agnostic distribution (Module 01). |
| Adopt ORT's EP ordering universally | Only ORT implements it; and ORT is the one runtime whose source could not be verified in this session. |

## Open questions (must be resolved before Accepted)

1. Can `observedAccelerators` be obtained on LiteRT 2.x without vendor-specific extensions? (UNKNOWN)
2. Does ExecuTorch `MethodMeta` report backend identity per delegate? (STRONGLY_INFERRED, unverified)
3. Is `preferredOrder` needed at all in v1, given only MNN/ORT can honour it? (PROPOSED: no)
4. Where is `allowedAccelerators` validated — resolver (RA03) or adapter (RA08)? (PROPOSED: RA08, pure
   metadata, so the resolver can use the report for fallback.)

## References

- `frameworks/COMPARISON.md` §2 ("backend priority means four different things"), §4 (must not reimplement)
- `frameworks/EXECUTORCH_INTERNALS.md` §2, §5
- `frameworks/LITERT_INTERNALS.md` §3, §4
- All fetches recorded with HTTP status in `frameworks/COMPARISON.md` §6; raw copies in `frameworks/_raw/`
