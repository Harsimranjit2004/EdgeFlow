# M8 Contracts + Predictor Compatibility / Invariant Matrix

**Policy:** ADR-0025 · **Evidence:** `docs/evidence/m8/contract-gate.json`, `docs/evidence/m8/m8-conformance.log`
**Executed platform:** macOS arm64 host, ExecuTorch 1.5.0+985c1cec Debug, explicit host runtime-capability snapshots
**Golden tolerance:** atol 1e-5 / rtol 1e-4 (TinyCNN via M0 factory predictor) · **Observed:** 2.23517418e-08

Status: **Pass** (executed on declared host tuple), **Unverified** (not executed/not claimed), **Not claimed**, **Out of scope**.

| # | Requirement | Evidence | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|---|
| 1 | Immutable versioned contract schema v1; schema version separate identities | unit + C11 | Pass | — | — | — | — |
| 2 | One-sided/bundled named ports bounded (≤4/side); duplicate/invalid names reject | unit + C11 | Pass | — | — | — | — |
| 3 | Explicit layout/normalization/optionality/semantic/precision; unspecified rejected | unit + C11 | Pass | — | — | — | — |
| 4 | Static and bounded dynamic shapes; unbounded/min>max/over-bound reject | unit + C11 | Pass | — | — | — | — |
| 5 | Explicit numeric bounds/finite flags; NaN/Inf/impossible bounds reject | unit + C11 | Pass | — | — | — | — |
| 6 | Namespaced bounded app metadata; never changes tensor semantics | unit + C11 | Pass | — | — | — | — |
| 7 | Canonical serialize/deserialize lossless round-trip + stable SHA-256 digest | unit + C11 | Pass | — | — | — | — |
| 8 | Small buffer EF_QUOTA + required length | unit + C11 | Pass | — | — | — | — |
| 9 | Unknown critical fields reject; additive `opt.*` ignored; schema v2 rejects | unit + C11 | Pass | — | — | — | — |
| 10 | Stable privacy-safe error taxonomy; no raw values/unknown strings echoed | unit + C11 | Pass | — | — | — | — |
| 11 | Layer 1 structure/schema matrix | unit + C11 | Pass | — | — | — | — |
| 12 | Layer 2 static dtype/rank/shape/layout/constraint matrix | unit + C11 | Pass | — | — | — | — |
| 13 | Layer 3 runtime compatibility from validated finalized capability snapshot | unit + C11 | Pass | — | — | — | — |
| 14 | Layer 3 unknown capability distinct from unsupported dtype/precision | unit + C11 | Pass | — | — | — | — |
| 15 | Layer 3 invalid/unfinalized snapshot rejected; pure read-only | unit + C11 | Pass | — | — | — | — |
| 16 | Layer 4 layout mismatch (NHWC vs NCHW) rejected before execution | unit + C11 | Pass | — | — | — | — |
| 17 | Layer 4 missing required vs explicit optional absence | unit + C11 | Pass | — | — | — | — |
| 18 | Layer 4 byte length, finite/NaN/Inf, numeric bounds, dynamic bounds | unit + C11 | Pass | — | — | — | — |
| 19 | Deterministic multi-error first error in contract port order | unit | Pass | — | — | — | — |
| 20 | Output validation before exposure/downstream; missing/mismatch reject | unit + C11 | Pass | — | — | — | — |
| 21 | M1 manifest static dtype/rank/dims mapping; explicit semantic declaration | unit + C11 | Pass | — | — | — | — |
| 22 | Model contract vs manifest mismatch rejected (`PREDICTOR_MODEL_CONTRACT`) | unit + C11 | Pass | — | — | — | — |
| 23 | Allowlisted conversion op list/describe; unknown id/version stable errors | unit + C11 | Pass | — | — | — | — |
| 24 | Conversion declared copies=1/allocations=1/bounded max resource | unit + C11 | Pass | — | — | — | — |
| 25 | Conversion golden numerical output + output descriptor/layout | unit + C11 | Pass | — | — | — | — |
| 26 | Operation copy/resource envelope enforced; output contract revalidated | unit + C11 | Pass | — | — | — | — |
| 27 | Invalid input fails before allocation; failure cleanup exactly once | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 28 | Unapproved custom op not selectable; bad schema/signature/resources reject | unit | Pass | — | — | — | — |
| 29 | Predictor spec identity distinct from model artifact/provider; exact pins | unit + C11 | Pass | — | — | — | — |
| 30 | Predictor spec canonical round-trip preserves fields/op refs/contracts | unit + C11 | Pass | — | — | — | — |
| 31 | Registry immutable duplicate conflict; deterministic list/lookup | unit + C11 | Pass | — | — | — | — |
| 32 | Exact resolution: model digest/state + trust verdict + runtime snapshot | unit + C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 33 | Exact resolution: provider id/version + output contract match | unit + C11 | Pass | — | — | — | — |
| 34 | Exact resolution: operation id/version + typed contract chain | unit + C11 | Pass | — | — | — | — |
| 35 | Missing spec/model/provider/op; digest mismatch; untrusted; trust mismatch reject | unit + C11 | Pass | — | — | — | — |
| 36 | Runtime unknown/incompatible vs unknown rejection; no fallback | unit + C11 | Pass | — | — | — | — |
| 37 | Required runtime id / exact snapshot key constraints (stale) | unit + C11 | Pass | — | — | — | — |
| 38 | Resolution report deterministic, canonical SHA-256 digest, tamper rejected | unit + C11 | Pass | — | — | — | — |
| 39 | M0 factory through M3 creates predictor; no partial on failure | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 40 | Real TinyCNN factory warm/predict golden parity | C11 | Pass | Unverified | Unverified | Unverified | Unverified |
| 41 | No raw payloads in errors/telemetry; no M8 telemetry events added | unit + C11 + scan | Pass | — | — | — | — |
| 42 | Predispatch adapter-call negative (pure validators) | architecture + metric | Pass | — | — | — | — |
| 43 | Public headers runtime-neutral; ABI 121/121; ctest 63/63 | gate | Pass | — | — | — | — |
| 44 | Physical Android/iOS contract/predictor lanes | not executed | Unverified | Unverified | Unverified | — | — |
| 45 | Android emulator / iOS simulator contract/predictor lanes | not executed | Unverified | — | — | Unverified | Unverified |
| 46 | Release/sanitizer + large model/multi-artifact matrix | host Debug tinycnn only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 47 | Real camera/file/network input providers | metadata abstraction only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 48 | M14 React Native/native facade and npm SDK packaging | out of scope | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 49 | Remote/arbitrary executable operation loading | explicitly forbidden/out of scope | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 50 | Domain media/tokenizer contract frameworks; non-tensor contracts | out of scope | Out of scope | Out of scope | Out of scope | Out of scope | Out of scope |
| 51 | Device performance/OOM/jetsam guarantees; exact OS memory | inherited bounds | Not claimed | Not claimed | Not claimed | Not claimed | Not claimed |
