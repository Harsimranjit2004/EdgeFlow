# M3 Runtime Adapter Compatibility Matrix

**Policy:** ADR-0020 · **Evidence:** `docs/evidence/m3/runtime-gate.json` and `docs/evidence/m3/m3-conformance.log`
**Executed platform:** macOS 26.6.2 arm64 (host), ExecuTorch 1.5.0+985c1cec host Debug archives
**Model tuple:** tinycnn.pte sha256 `b1b35f7744705562f63964390c928152340fdc41e7d79bbe558fafaf209168c3` (26,024 B), model `tinycnn` v1 variant `fp32`, manifest digest from M3 fixtures
**Golden tolerance (predeclared):** atol 1e-5 / rtol 1e-4 · **Observed max abs error:** 2.23517418e-08

Status vocabulary: **Pass** (executed on declared host tuple), **Unverified**
(not executed / not claimed), **N/A** (out of accepted scope, explicit).

| # | Requirement / test | Evidence | Host arm64 | Android device | iOS device | Android emulator | iOS simulator |
|---|---|---|---|---|---|---|---|
| 1 | Fake adapter lifecycle Created→Validated→Loaded→Closed | `edgeflow_runtime_adapter_test` | Pass | — | — | — | — |
| 2 | Out-of-order calls rejected `EF_INVALID_STATE` | adapter unit | Pass | — | — | — | — |
| 3 | Pinned artifact mismatch on load rejected | adapter unit | Pass | — | — | — | — |
| 4 | Validate/load/warm/execute failure mapping + cleanup | adapter unit | Pass | — | — | — | — |
| 5 | Duplicate close idempotent, close releases once | adapter unit | Pass | — | — | — | — |
| 6 | Failed execute clears partial output | adapter unit | Pass | — | — | — | — |
| 7 | Output buffer independent after later calls/close/destroy | adapter unit + C11 predictor | Pass | — | — | — | — |
| 8 | Bridge maps errors to StatusError; provider set/clear | adapter unit | Pass | — | — | — | — |
| 9 | Capability provenance/source/confidence validated | capability unit + C11 probe | Pass | — | — | — | — |
| 10 | Tri-state facts: unknown never promoted to supported | capability unit + C11 probe | Pass | — | — | — | — |
| 11 | Configured backend vs observed backend distinct | capability unit + C11 probe/serialization | Pass | — | — | — | — |
| 12 | Operator inventory unknown (0 ops listed) | capability unit + C11 probe | Pass | — | — | — | — |
| 13 | Malformed/unfinalized capability payload rejected | capability unit + C11 | Pass | — | — | — | — |
| 14 | Deterministic capability serialization | capability unit + C11 | Pass | — | — | — | — |
| 15 | Snapshot staleness on version/build/fact change | capability unit + C11 | Pass | — | — | — | — |
| 16 | Exact pinned resolution (provided + live probe) | C11 `resolve_exact_valid` | Pass | Unverified | Unverified | Unverified | Unverified |
| 17 | Unknown operator requirement → probe-needed | C11 `unknown_operator_probe_needed` | Pass | Unverified | Unverified | Unverified | Unverified |
| 18 | Stale capability snapshot → probe-needed, not selected | C11 `resolve_stale_snapshot_probe_needed` | Pass | Unverified | Unverified | Unverified | Unverified |
| 19 | Untrusted verdict/digest mismatch/wrong pin/not installed | C11 `resolve_untrusted_digest_and_not_installed` | Pass | Unverified | Unverified | Unverified | Unverified |
| 20 | Missing artifact blob rejected explicitly | C11 `resolve_missing_artifact_blob` | Pass | Unverified | Unverified | Unverified | Unverified |
| 21 | Malformed resolver args/digests/capabilities rejected | C11 `resolve_argument_errors` | Pass | Unverified | Unverified | Unverified | Unverified |
| 22 | Signed import + pinned resolution + load + warm + specs + TinyCNN parity | C11 `signed_import_tinycnn_fixtures`, `predictor_pinned_parity_and_ownership` | Pass | Unverified | Unverified | Unverified | Unverified |
| 23 | Repeated create/load/run/destroy lifecycle | C11 same case | Pass | Unverified | Unverified | Unverified | Unverified |
| 24 | Adapter vs manifest tensor-contract disagreement rejected pre-execution | C11 `adapter_manifest_disagreement` | Pass | Unverified | Unverified | Unverified | Unverified |
| 25 | Stale pin/record/artifact rejected at predictor create | C11 `predictor_stale_pin_rejected` | Pass | Unverified | Unverified | Unverified | Unverified |
| 26 | Runtime provider unavailable explicit (no permissive default) | C11 `runtime_unavailable_explicit` | Pass | Unverified | Unverified | Unverified | Unverified |
| 27 | Public headers runtime-neutral (no ExecuTorch tokens) | gate token scan + C11 compile | Pass | — | — | — | — |
| 28 | Public ABI inventory 63/63, ABI v1 additive | `scripts/check_public_abi.py` | Pass | — | — | — | — |
| 29 | Full host regression suite 53/53 | `ctest` | Pass | — | — | — | — |
| 30 | Log privacy scan | gate script | Pass | — | — | — | — |
| 31 | Physical Android execution | not executed | Unverified | Unverified | — | — | — |
| 32 | Physical iOS execution | not executed | Unverified | — | Unverified | — | — |
| 33 | Android emulator execution | not executed | Unverified | — | — | Unverified | — |
| 34 | iOS simulator execution | not executed | Unverified | — | — | — | Unverified |
| 35 | Release-optimized runtime | Debug archives only | Unverified | Unverified | Unverified | Unverified | Unverified |
| 36 | Sanitizer-instrumented runtime archives | not built/run | Unverified | Unverified | Unverified | Unverified | Unverified |
| 37 | Other models/dtypes/shapes/operators (beyond tinycnn fp32 pte) | not exercised | Unverified | Unverified | Unverified | Unverified | Unverified |
| 38 | GPU/NPU backend observation | no instrumentation evidence; observed backend unknown | Unverified | Unverified | Unverified | Unverified | Unverified |
| 39 | Operator inventory support claims | no approved extraction; operator_inventory_known = 0 | N/A (not claimed) | N/A | N/A | N/A | N/A |
| 40 | Multi-runtime / TUF / mobile facades | out of M3 scope | N/A | N/A | N/A | N/A | N/A |
