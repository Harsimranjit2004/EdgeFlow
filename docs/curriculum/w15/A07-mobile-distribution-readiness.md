# W15-A07 — Android/iOS Distribution Readiness
**Status:** explicit decision — **NOT READY / DO NOT PUBLISH** (ADR-0029).
- Android Maven/AAR: host AAR exists with 151-symbol arm64/x86_64 core and JVM tests pass, but physical Android device validation, Maven coordinates/group ownership, signing, public repository, license and consumer instructions are absent → do not publish to Maven/Google repositories; no Android publish workflow created.
- iOS SwiftPM/CocoaPods: host Swift tests pass and 3-slice xcframework exports 151 symbols, but physical iOS device validation, Apple distribution identity/signing, SPM public repo coordinates/CocoaPods trunk ownership and license are absent → do not publish pods/package or release archives; no iOS publish workflow created.
- `bindings/release/channels.json` records both channels blocked_device_and_distribution; docs/releases/channels.md lists required prerequisites. No native platform artifact is uploaded anywhere.
