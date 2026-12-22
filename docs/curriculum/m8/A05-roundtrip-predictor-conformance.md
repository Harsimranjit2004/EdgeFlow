# M8-A05 — Contract Round-Trip and Predictor Conformance

**Status:** host arm64 Pass; physical Android/iOS/emulator/simulator contract/predictor lanes, Release/sanitizer/large-model, real providers, M14 facade/npm SDK, external/arbitrary ops, domain media/tokenizer contract framework **Unverified/out of scope** (ADR-0025)
**Evidence:** `scripts/run_m8_contract_gate.py` -> `docs/evidence/m8/`
**Report/matrix:** `docs/m8/contract-gate-report.md`, `docs/m8/contract-gate-matrix.md`

## Implemented gate coverage
- Matrix covers contract schema v1 (static/bounded dynamic/metadata/optionality), M1 manifest versions/mapping, M3 capability snapshots (supported/unknown/unsupported/invalid), operation versions + allowlist/custom policy, provider versions/contracts, predictor specs and exact pins.
- Schema round-trip: contract serialize/deserialize canonical text/digest preserved; optional additive `opt.*` ignored; unknown critical/schema v2 rejected; predictor spec round-trip preserves embedded contracts, op refs, constraints and resolves to identical resolution digest.
- Four validation layers separately/combined; request layout mismatch rejected before adapter; NaN/Inf/bounds/missing/optional/byte length; output validation before exposure/download; predispatch adapter-call metric 0 (pure validators; no runtime/session/registry execution state touched).
- Conversion/operation golden vector copy count=1/bytes accounting/output revalidation/failure cleanup; custom op signature/allowlist/failure/resource tests; no raw values in errors/telemetry.
- Exact dependency chain resolution, stale/missing/untrusted/digest/model-contract/provider/operation/chain/unknown/incompatible/constraint failures with no fallback or partial creation; resolution digest reproducible.
- Real TinyCNN through M1 import_signed/M2 trust/M3 pinned resolution → M8 resolution → M0 factory predictor warm/predict golden parity **2.23517418e-08**; spec round-trip reproduces resolution digest; tampered resolution rejected with predictor null.
- Full host `ctest` **63/63**, public ABI inventory **121/121** (M0 21 + M1 26 + M2 10 + M3 6 + M4 16 + M5 9 + M6 4 + M7 9 + M8 20 additive), headers runtime-neutral, log privacy scan, clean revision evidence.

## Acceptance / handoff
- Round-trip preserves semantics; compatibility/errors stable and specific; exact pins deterministic; inputs/outputs validated at correct boundaries; unsupported combinations fail safely; untested combinations labeled Unverified.
- Delivers stable contract/predictor interface and conformance report to M9 reliability/adaptive work and M14 mobile facade/packaging; evidence binds schema versions, hashes of sources/models, model digest, snapshot key, resolution digests and output summary without raw payloads.
