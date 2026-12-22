# M14 — Full SDK (host-verified slice)

**State:** done as **host-verified SDK v2 pilot slice** (ADR-0028, 2026-12-22). Physical Android/iOS devices, Expo dev build/native module, registry publication and manual browser review are **Unverified/not done** and block a universal mobile release claim. C ABI v1 remains unchanged at **151 additive exports**.

| Assignment | Page | Result |
|---|---|---|
| A01 Public Surface and Type Parity | [A01](A01-public-surface-type-parity.md) | Canonical surface v2 audits 151 exports; 20 status codes; 11 capability rows; TS/Kotlin/Swift parity |
| A02 Android Kotlin Binding and Package | [A02](A02-android-kotlin-binding.md) | SDK surface v2; JVM tests; NDK rebuild; AAR with 151-symbol native core; device Unverified |
| A03 iOS Swift Binding and Package | [A03](A03-ios-swift-binding.md) | SDK surface v2; 22 Swift tests; 3-slice xcframework with 151 symbols; device Unverified |
| A04 React Native TypeScript and Expo | [A04](A04-react-native-expo.md) | 19 host tests; async-only; SDK info/capability report; dev build/Expo Unverified |
| A05 Native Packaging and Compatibility | [A05](A05-packaging-compatibility.md) | SDK manifest pins/checksums; AAR/xcframework/npm pack; local/private artifacts |
| A06 CLI and Manifest Tooling | [A06](A06-cli-manifest-tooling.md) | `edgeflow_cli` reuses core canonical parser/digest; fixtures; stable exit codes |
| A07 Multi-Page Developer Website | [A07](A07-developer-website.md) | `developer-website/` 18 pages, 21 labeled samples, offline/accessible/contrast checked |
| A08 Compatibility and Release Acceptance | [A08](A08-release-acceptance.md) | Gate 16/16 checks; host slice GO; universal mobile NO-GO (Unverified device rows) |

Artifacts: `bindings/contract/public-surface.v2.json`, `bindings/release/sdk-manifest.json`, `developer-website/`, `core/tools/edgeflow_cli.cpp`, `scripts/check_m14_surface.py`, `scripts/check_m14_website.py`, `scripts/run_m14_release_gate.py`, evidence `docs/evidence/m14/`, report/matrix `docs/m14/`.
