# W15-A01 — Release Identity and Channel Inventory

**Checked baseline:** M14 `main` clean at `8cf10f3` before W15 edits; SDK `2.0.0`,
C ABI v1 **151** additive exports, `ctest` 67/67, M14 gate 16/16; see
`docs/evidence/m14/`. Handoff claims were re-checked against the checkout.

## One package identity (proposed)
- Official proposed name: **`@harsimranjit/edgeflow-sdk`** (consistent across
  `bindings/react-native/package.json`, package-lock, README, website, release notes
  and workflows). Status: **proposed, not published**.
- The earlier W7 React Native package name is retired from public metadata because
  the unrelated npm `@edgeflow` scope is not confirmed as project-owned.
- License: **MIT** — repository `LICENSE` added (Copyright 2026 Harsimranjit Singh); owner approved the pilot package identity. npm account `harsimranjit` is logged in; publishing requires 2FA OTP or trusted-publisher configuration.
- npm lookup evidence on build host: `npm view @harsimranjit/edgeflow-sdk`
  → 404; `npm whoami` → `ENEEDAUTH`. Ownership cannot be confirmed while logged out.

## Channel matrix

| Channel | Artifact | Prepared | Published | Blockers |
|---|---|---|---|---|
| npm pilot | `@harsimranjit/edgeflow-sdk@2.0.0` (README, LICENSE, package.json, `dist/src` JS+d.ts) | audit + `publish-npm.yml` | **Yes** — https://www.npmjs.com/package/@harsimranjit/edgeflow-sdk | trusted publisher for future workflow versions not yet configured |
| GitHub Pages docs | `developer-website/` 19 static pages + sitemap/robots | generator + `deploy-pages.yml` | **Yes** — https://harsimranjit2004.github.io/EdgeFlow/ | none (MIT license, owner-approved pilot) |
| GitHub Release | tag `sdk-v2.0.0`, npm tarball, source tar.gz, SHA256SUMS, release-manifest.json | asset builder + `release-github.yml` | **Yes** — https://github.com/Harsimranjit2004/EdgeFlow/releases/tag/sdk-v2.0.0 | none (pilot release with checksummed assets) |
| Android Maven/AAR | local `dev.edgeflow.android` AAR | local host AAR | **No** | physical Android device gates, Maven coordinates/ownership/signing, license |
| iOS SwiftPM/CocoaPods | local SwiftPM + xcframework | local host build | **No** | physical iOS device gates, Apple distribution identity/signing/coordinates, license |

## Version identities kept distinct
SDK surface `2.0.0` (`edgeflow.sdk.surface.v2`) ≠ C ABI v1 (151 exports; unchanged)
≠ native runtime version (host ExecuTorch 1.5.0 for host slice; standalone mobile
core embeds no runtime).

## Rollback
- npm: keep previous exact version/checksum; use registry unpublish policy or publish
  a replacement patch with deprecation notice; never overwrite a version.
- GitHub Release: draft may be deleted; tags are immutable and never force-moved.
- Pages: disable deployment or redeploy a previous commit via `workflow_dispatch`.
- Rollback does not retarget manifests/runtime pins; exact pins stay recorded.
