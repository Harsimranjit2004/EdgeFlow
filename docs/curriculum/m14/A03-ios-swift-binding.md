# M14-A03 — iOS Swift Binding and Package
**Status:** host verified; physical device Unverified (ADR-0028)
- SwiftPM `EdgeFlow` 2.0.0 exposes status constants 12–19, `EdgeFlowSdk.sdkInfo`/`capabilityReport`, typed errors/results, closeable wrappers and DispatchQueue async wrappers; no raw pointers or vendor types escape.
- Rebuilt `CEdgeFlow.xcframework` from current standalone core for `macos-arm64`, `ios-arm64-simulator`, `ios-arm64`; each static slice exports 151 `ef_*` symbols and embeds all public headers. Fixed public header relative includes (`ef_contract.h`, `ef_reliability.h`, `ef_stream.h`) so framework module builds cleanly.
- `swift test` passes 22/22 on macOS host (16 facade + 4 real C ABI + 2 M14 SDK); C ABI tests verify additive status strings from the rebuilt framework. iOS physical device, M14 simulator run, framework linking in a clean Xcode app, background/termination lifecycle, R8-equivalent dead stripping and real mobile runtime remain Unverified/not done.
