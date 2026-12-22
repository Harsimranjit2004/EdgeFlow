# W15-A01 — Release Identity and Channel Inventory
**Status:** done host (ADR-0029); public publication blocked.
- Proposed one identity `@harsimranjit2004/edgeflow-sdk` (not published) used consistently in package metadata/README/website/workflows/release notes; old `@edgeflow` name removed from public metadata because unrelated scope ownership unconfirmed.
- License `UNLICENSED`, no repository LICENSE → public visibility/npm/Pages/Release blocked pending owner decision.
- `bindings/release/channels.json` + `docs/releases/channels.md` matrix: npm pilot prepared/blocked; GitHub Pages prepared/not deployed; GitHub Release prepared/not created; Android Maven/AAR and iOS SwiftPM/CocoaPods blocked by device gates + coordinates/signing/license. Rollback steps documented.
- Baseline re-checked: M14 main `8cf10f3`, SDK 2.0.0, C ABI v1 151, M14 gate 16/16; npm lookup 404 + `npm whoami` ENEEDAUTH recorded as unauthenticated evidence.
