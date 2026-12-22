# W15-A03 — npm Publication Automation
**Status:** workflow prepared; not executed (ADR-0029).
- `.github/workflows/publish-npm.yml`: `workflow_dispatch` only, explicit confirmation string, tag `sdk-v2.0.0` must equal HEAD, repository guard, `vars.NPM_PUBLISH_APPROVED == 'true'`, protected environment `npm-publish`, `id-token: write`, `contents: read`.
- Preflight: surface parity, `npm ci`, `npm test`, `build_w15_release_assets.py --tag sdk-v2.0.0 --require-tag --require-publish-ready` (fails while npm auth/scope blockers exist), checksum output.
- Publish: `npm publish --access public --provenance` using npm trusted publishing (must be configured for package/owner) or reviewed token strategy; then `npm view` registry metadata verification and job summary checksums. No auto publish on push/tag; no token stored in repo.
- Negative control in W15 gate confirms `--require-publish-ready` exits nonzero for the current UNLICENSED/missing-LICENSE state.
