# W15 — Public Distribution, Documentation Hosting and Package Discovery

**State:** host release pipeline/readiness prepared; **public distribution BLOCKED** (ADR-0029, 2026-12-22) — owner license/package-name/scope approval and npm authentication are required; GitHub Pages/Release not deployed, mobile binary publication blocked. Physical Android/iOS devices remain Unverified.

| Assignment | Page | Result |
|---|---|---|
| A01 Release identity and channel inventory | [A01](A01-release-identity-channels.md) | Channels/owner decisions; one proposed identity; npm auth/scope blocker |
| A02 npm package readiness | [A02](A02-npm-package-readiness.md) | Package metadata/tarball audited; publish blockers reported |
| A03 npm publication automation | [A03](A03-npm-publication-automation.md) | Manual protected provenance workflow prepared; blocked by approval/license |
| A04 GitHub Pages documentation | [A04](A04-github-pages-docs.md) | 19-page offline site + manual Pages workflow; not enabled |
| A05 GitHub Release/artifacts | [A05](A05-github-release-artifacts.md) | Asset builder + checksums + draft-release workflow; no tag/release created |
| A06 Package discovery/metadata | [A06](A06-package-discovery-metadata.md) | Consistent README/package/website/repo metadata docs |
| A07 Android/iOS distribution readiness | [A07](A07-mobile-distribution-readiness.md) | Explicit NO publication decision for Maven/SPM/CocoaPods |
| A08 End-to-end public release gate | [A08](A08-public-release-gate.md) | Readiness gate + NO-GO/blocked public distribution evidence |

Reference demo package: `examples/sdk-demo/` (uses every public SDK v2 export/method; private, not published).

Docs: `docs/releases/README.md`, `docs/releases/channels.md`, `docs/releases/sdk-v2.0.0.md`, `docs/releases/repository-metadata.md`; machine config `bindings/release/channels.json`; gate `scripts/run_w15_release_gate.py`; evidence `docs/evidence/w15/`.
