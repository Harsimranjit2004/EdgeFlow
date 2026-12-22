# EdgeFlow SDK v2.0.0 — host-verified pilot (release notes draft)

> **Status: npm package @harsimranjit/edgeflow-sdk@2.0.0 PUBLISHED; GitHub Release published for tag `sdk-v2.0.0` as host-verified pilot.** Package identity
> `@harsimranjit/edgeflow-sdk` is owner-approved for the pilot; license is **MIT**
> (`LICENSE`, Copyright 2026 Harsimranjit Singh). npm authentication/scope
> confirmation is still required before public npm publication. GitHub Pages and
> GitHub Release workflows are prepared; deployment/tag creation is pending owner
> approval variables/environment setup.

## What this is
EdgeFlow SDK **2.0.0** is a **host-verified pilot slice** of the M14 SDK surface:
- canonical surface `edgeflow.sdk.surface.v2` audits all **151** additive C ABI v1
  exports across M0–M10 and defines 20 status codes and 11 capability rows;
- curated M0 workflow facades (`EdgeFlowEngine` → `EdgeFlowPredictor` →
  `EdgeFlowRun` → copied output) are host-verified in React Native TS (19 tests),
  Android Kotlin JVM tests, iOS Swift macOS tests (22) and a clean C11 consumer;
- `edgeflow_cli` (`edgeflow.cli.v1`) validates/inspects/digests canonical manifests
  using the core parser/digest/SHA-256 with stable exit codes;
- `developer-website/` is a 19-page offline docs site with 22 labeled samples;
- local packaging: Android AAR (arm64-v8a/x86_64, 151-symbol core), iOS 3-slice
  xcframework (151 symbols each), npm tarball (host audited).

C ABI remains **v1** (151 exports); SDK v2 is not ABI v2. Native runtime version is
independent (host ExecuTorch 1.5.0; mobile packages embed standalone core).

## Not included / gated / Unverified
- **Unverified device checks:** physical Android device, physical iOS device, Expo
  custom development build / React Native native module target, M14 simulator/
  emulator runs, R8/minification device validation, real ExecuTorch mobile runtime,
  manual browser/screen-reader review.
- **Gated:** M1–M10 language facade methods remain `gated` in SDK v2 (C ABI shipped
  host-verified; only M0 workflow callable in facades).
- **Out of scope:** zero-copy, camera/native-buffer claims, M11–M13, Flutter/Unity/
  Python SDK targets, native platform artifact publication.

## Artifacts (built from the tagged commit only)
Built by `python3 scripts/build_w15_release_assets.py --tag sdk-v2.0.0 --require-tag --require-publish-ready`
(when approval gates are satisfied):
- `harsimranjit2004-edgeflow-sdk-2.0.0.tgz` — npm pilot tarball (README,
  package.json, `dist/src/*.js`, `dist/src/*.d.ts`; no repo/source/tests/secrets).
- `edgeflow-sdk-2.0.0-source.tar.gz` — immutable `git archive` of the tag.
- `SHA256SUMS` — SHA-256 of both artifacts.
- `release-manifest.json` — schema `edgeflow.release.manifest.v1` with commit/tag
  identity, artifact sizes/checksums, tarball contents, publishing blockers and
  missing device checks.

Exact checksums are produced at release time from the tagged commit and must be
compared with `sha256sum -c SHA256SUMS`; do not trust locally rebuilt binaries.

## Install (only after approval/publication; currently not installable)
```bash
npm install @harsimranjit/edgeflow-sdk@2.0.0
```
Local pilot verification before publication:
```bash
cd bindings/react-native && npm ci && npm test
python3 scripts/check_m14_surface.py
python3 scripts/check_m14_website.py
python3 scripts/build_w15_release_assets.py --out-dir /tmp/w15-assets
```

## Compatibility and sources
- SDK `2.0.0`; C ABI v1 (151 exports); schema versions: manifest 1, runtime
  capabilities 1, telemetry 1, contract 1, stream packet 1, CLI output 1, SDK
  surface 2. See `bindings/release/sdk-manifest.json` and
  `bindings/release/channels.json`.
- Documentation: developer website (`developer-website/`) and `docs/releases/`.

## Rollback / known-bad
- Roll back by reinstalling the previous exact package version; keep manifests and
  runtime pins unchanged.
- A known-bad version is marked deprecated/yanked with replacement guidance; no
  version is overwritten.
- Draft Releases can be deleted; source tags are immutable and never moved.
