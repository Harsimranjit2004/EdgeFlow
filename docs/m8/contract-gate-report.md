# M8 Contracts + Predictor Release Gate Report

**Gate:** M8 — Contracts + Predictor (host/core + additive public C ABI slice)
**Policy / decision:** ADR-0025 · **Evidence:** `docs/evidence/m8/contract-gate.json`, `docs/evidence/m8/m8-conformance.log`
**Matrix:** `docs/m8/contract-gate-matrix.md` · **Owner / reviewer:** Harsimranjit Singh (repository owner)
**Date:** 2026-12-22 · **Branch:** `main` (merged from `m8-contracts-predictor`)

## 1. Outcome

**Host arm64 gate: PASS** for the implemented M8 scope. Required C11 conformance
cases **3 / 3 PASS**; unit suite pass (`EdgeFlowContractUnitTest`: schema/privacy/
round-trip, four layers, operation registry/custom policy, spec registry/digest);
full host `ctest` **63 / 63**; public ABI inventory **121 / 121** (M0 21 + M1 26 +
M2 10 + M3 6 + M4 16 + M5 9 + M6 4 + M7 9 + M8 20 additive); public headers
runtime-neutral; log privacy scan pass. **Unverified:** physical
Android/iOS/emulator/simulator contract/predictor lanes, Release/sanitizer and
large-model/multi-artifact matrices, real camera/file/network providers, M14
facade/npm SDK, external/arbitrary operations, domain media/tokenizer contract
framework.

## 2. Evaluated tuple

| Item | Value |
|---|---|
| Source revision | `source_revision.commit` in `docs/evidence/m8/contract-gate.json` (`dirty` false required) |
| Platform | macOS arm64 host only, Debug |
| Public ABI | ABI v1 additive; 20 `ef_contract_*`/`ef_operation_*`/`ef_predictor_*` exports; inventory 121; no existing symbol/signature/struct changed |
| Contract schema | schema v1; bounded 4 ports/side, 128 B metadata, explicit layout/normalization/optionality/semantic/precision/bounds; static + bounded dynamic shapes; metadata never affects tensor semantics |
| Error taxonomy | closed layer/code enum + port index/name token + fixed template message; no raw payload values echoed |
| Validation layers | 1 structure/schema → 2 static types/shapes/layouts/constraints → 3 runtime capability compat (unknown vs unsupported, validated snapshot, pure) → 4 instance values/outputs before exposure |
| Conversion | `layout_nhwc_to_nchw_normalize` v1: UINT8 NHWC `[1,H,W,3]` → FLOAT32 NCHW `[1,3,H,W]` 0..1, `value/255.0f`, declared copies 1 / allocations 1 / bounded max resource |
| Predictor resolution | exact model id/version/variant/64-hex digest, M2 trust exact digest, M3 runtime resolution snapshot key, provider id/version+contract, op id/version+contract chain; canonical SHA-256 resolution digest; no fallback/latest |
| Real TinyCNN tuple | manifest `fc986c8842d631adbefb28821cfde2a74b611ba69f46ced9975a3de54145917e`; capability snapshot key in evidence; resolution digests for plain and conversion specs in evidence |
| Golden parity | TinyCNN via M0 factory predictor: max abs error **2.23517418e-08** (atol 1e-5/rtol 1e-4) |
| Predispatch negative | adapter calls on pre-dispatch rejection metric **0**; pure validator/operation/predictor precheck architecture |
| Evidence | `cases`, `metrics`, `artifacts` in `docs/evidence/m8/contract-gate.json`; no raw model inputs/outputs in log/evidence |

## 3. Matrix summary

All executed rows Pass on host arm64; target/device/out-of-scope rows remain
Unverified/not claimed — see `docs/m8/contract-gate-matrix.md`.

## 4. Permitted product statements (bounded)

* EdgeFlow contract schema v1 is explicit, immutable, versioned, typed and
  bounded; layout/normalization/semantic facts are never inferred from port
  names, shapes or suffixes; canonical text round-trips losslessly with stable
  SHA-256 digest; unknown critical fields/schema v2 reject deterministically
  while additive `opt.*` lines are ignored.
* Four ordered validation layers are implemented (structure/schema, static
  types/shapes/layouts/constraints, runtime capability compatibility with
  unknown distinct from unsupported, instance values/output validation before
  exposure); NHWC vs NCHW mismatch is rejected before execution unless a
  declared operation is used; errors are stable, specific and carry no raw
  values/payloads.
* Allowlisted conversion operation `layout_nhwc_to_nchw_normalize` v1 declares
  typed input/output contracts, 1 copy/1 allocation/bounded resource, produces
  golden normalized NCHW output, revalidates output against downstream
  contracts and cleans up exactly once on failure; unapproved custom operations
  cannot be selected and registration alone is not trust.
* Named predictors are distinct from model artifacts and providers; specs are
  immutable and resolved exactly to model record/digest, M2 trust verdict, M3
  runtime snapshot, provider contract and operation versions/contract chain;
  resolution reports are deterministic with reproducible SHA-256 digest; missing,
  stale, untrusted, mismatched or incompatible dependencies fail without partial
  objects, fallback or latest retargeting.
* Resolution hands off to the existing M0 predictor factory through M3
  (`ef_runtime_predictor_create`) without private worker pools; tampered or
  untrusted resolutions are rejected with no predictor; real TinyCNN prediction
  kept golden parity 2.23517418e-08.
* M1 manifests are mapped by static dtype/rank/dims with layout/normalization/
  semantic declared explicitly; M1 manifests are not rewritten; M6 graph ports
  remain narrow and unchanged.

Statements **not** permitted: "verified on Android/iOS/emulators", "all
providers/operations supported", "arbitrary remote operation loading", "full
M14/npm SDK facade exists", "production performance/OOM guarantees", "domain
media/tokenizer contract framework complete".

## 5. Remaining risks / follow-ups

1. **Device evidence Unverified** — no physical Android/iOS/emulator/simulator
   contract/predictor resolution or conversion runs.
2. **Bounded relational shapes** — dynamic intervals supported; equality
   relations between dims (output H/W = input H/W) not expressible; operation
   outputs are runtime-revalidated against downstream contracts; chain checks
   overlap/range compatibility, not proof of shape equality.
3. **Provider abstraction only** — registration metadata/contract; real camera/
   file/network providers and lifetime/ownership implementations are M14/app
   work and untested here.
4. **Allowlist is compiled-in** — public ABI lists/executes built-ins only; no
   external code loading; internal custom seam is test-only and unapproved
   entries not selectable.
5. **Large value structs** — predictor spec embeds four contracts inline
   (4 ports/side, 128 B metadata); future growth requires versioned additive
   evolution; large stacks/ABI copies acceptable for host slice.
6. **Host Debug/tinycnn only** — Release/sanitizer, large model/multi-artifact
   matrices and device performance unverified; no performance claims.
7. **M14/mobile facade** — React Native/native facade and npm SDK packaging
   remain deferred; M9 reliability/adaptive scenarios beyond rejection semantics
   not covered.
8. **No M8 telemetry events** — M8 adds no event codes and stores no payloads
   in errors/evidence; future observability integration must preserve M7 privacy
   allowlist.
