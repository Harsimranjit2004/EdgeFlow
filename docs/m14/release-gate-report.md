# M14 Full SDK Release Gate Report

**Gate:** M14 — Full SDK (Host-verified SDK v2 pilot slice) · **Policy:** ADR-0028
**Evidence:** `docs/evidence/m14/release-gate.json`, `docs/evidence/m14/m14-release-gate.log` · **Matrix:** `docs/m14/release-gate-matrix.md`
**Date:** 2026-12-22 · **Owner:** Harsimranjit Singh · **Branch:** `main` (merged from `m14-sdk`)

## Decision
**GO (limited):** host-verified SDK v2 surface parity, M0 workflow facades, local packaging, manifest CLI and developer website may be reported as a pilot/host slice.
**NO-GO (universal mobile release):** physical Android/iOS devices, Expo development build/RN native module, M14 simulator/emulator runs, registry publication and M1–M10 mobile language API claims remain Unverified/gated and are blocked.
**C ABI:** v1 unchanged at **151 additive exports**. **SDK surface:** `2.0.0` (`edgeflow.sdk.surface.v2`).

## Evidence summary (host checks 16/16)
- **Surface parity:** `151/151` C exports audited (M0 21 + M1 26 + M2 10 + M3 6 + M4 16 + M5 9 + M6 4 + M7 9 + M8 20 + M9 12 + M10 18); 20 status codes; 11 capability rows; TypeScript, Kotlin and Swift SDK version/status/capability parity pass. M1–M10 language methods are gated (`binding=gated`).
- **Clean C consumer:** external C11 build against public headers + built core passes engine lifecycle, `EF_NOT_FOUND` path, last-error clear on success and additive status names (`EF_BUSY`, `EF_UNTRUSTED`, `EF_STALE`, `EF_CONFLICT`, `EF_ARCHIVE_REJECTED`).
- **React Native / TS:** `npm test` passes 19/19; `npm pack` produces local tarball; async-only contract, copied `Float32Array` outputs, typed additive errors and gated capability report verified; Expo dev build/device **Unverified**.
- **Android / Kotlin:** Gradle 9.6.0 + JDK 17 JVM unit tests pass (fake bridge + M14 SDK tests); `:edgeflow:assembleDebug` produces AAR containing `libedgeflow.so`/`libedgeflow_jni.so`; NDK 27 rebuilds arm64-v8a and x86_64 libs; arm64 core ELF exports **151** `ef_*` symbols. Fixed Android portability bugs (C language for vendored TweetNaCl; `std::min<uint64_t>`). Physical device **Unverified**.
- **iOS / Swift:** rebuilt xcframework with `macos-arm64`, `ios-arm64-simulator`, `ios-arm64` slices, each exporting **151** `ef_*` symbols with current headers (fixed framework-unfriendly prefixed includes in three public headers); `swift test` passes 22/22 on macOS host including real C ABI additive status strings. iOS device/M14 simulator run **Unverified**.
- **CLI:** `edgeflow_cli` (schema `edgeflow.cli.v1`) reuses core canonical parser/digest/SHA-256; valid digest matches SHA-256 of canonical manifest bytes; malformed/unknown-key exit 3; artifact mismatch exit 4; multi-artifact `--require-installable` exit 5; missing manifest exit 6; integrity separate from authenticity (`not_checked`), runtime compatibility (`unverified`), operator inventory (`unknown`).
- **Website:** 18 static locally navigable pages, 21 code samples each labeled verified/proposed/unverified, 0 broken local links/fragments, 0 external runtime dependencies, accessibility landmarks/keyboard facts, dark+light contrast ≥4.5. Manual/screen-reader review **Unverified**.
- **Packaging/provenance:** `bindings/release/sdk-manifest.json` consistent; checksums for AAR/xcframework slices/npm tarball recorded in evidence; toolchains/runtime pinned (host ExecuTorch 1.5.0 commit `985c1cec`; mobile standalone core). Registry publication/remote consumer resolution **Not done/Unverified**.
- **Core regression:** `ctest` 67/67; public ABI inventory 151/151; vendor tokens absent from public headers; privacy scan pass; clean revision recorded.

## Permitted statements
- "M14 SDK v2 surface audits all 151 additive C ABI v1 exports and has host-verified TS/Kotlin/Swift parity for SDK info, 20 status codes and 11 gated/verified capability rows."
- "M0 engine/predictor/run workflow facades are host-verified across React Native host tests, Android JVM tests, Swift macOS tests and a clean C consumer."
- "Android AAR and iOS 3-slice xcframework are locally buildable with 151-symbol native cores; manifest CLI and 18-page offline developer website pass automated conformance."
- "Physical-device/expo-dev-build/registry rows are Unverified; M1–M10 language facade methods are gated."

## Not permitted
"Universal mobile SDK release", "physical Android/iOS certified", "Expo development build verified", "M1–M10 mobile language APIs available", "published to Maven/CocoaPods/npm", "zero-copy", "camera streaming on device", "device thermal/backend support".
