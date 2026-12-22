# EdgeFlow release documentation (W15)

Public-distribution status for the **M14 host-verified SDK v2 pilot**. Current status:
**npm package `@harsimranjit/edgeflow-sdk@2.0.0` is published** (https://www.npmjs.com/package/@harsimranjit/edgeflow-sdk),
**GitHub Pages docs are deployed** (https://harsimranjit2004.github.io/EdgeFlow/) and
**GitHub Release `sdk-v2.0.0` is published** with checksummed artifacts
(https://github.com/Harsimranjit2004/EdgeFlow/releases/tag/sdk-v2.0.0). Mobile binary
channels remain blocked by missing physical-device evidence and distribution ownership.

| Document | Purpose |
|---|---|
| [channels.md](channels.md) | A01 channel/artifact inventory + owner decisions |
| [sdk-v2.0.0.md](sdk-v2.0.0.md) | Release notes draft, artifacts, checksums, rollback and missing device checks |
| [repository-metadata.md](repository-metadata.md) | A06 repository/package discovery metadata and consistency rules |
| [reference demo package](../../examples/sdk-demo/README.md) | Uses every public SDK v2 export/method with host mock; private reference, not published |

Machine-readable sources: `bindings/release/channels.json`,
`bindings/release/sdk-manifest.json`, `bindings/contract/public-surface.v2.json`.
Web discovery page: `developer-website/package.html`. Gate:
`scripts/run_w15_release_gate.py` (evidence in `docs/evidence/w15/`).

## Current blockers (2026-12-22)
- **License:** MIT (`LICENSE`) — resolved and owner-approved.
- **Package identity:** `@harsimranjit/edgeflow-sdk` is proposed. npm
  `whoami` returned `ENEEDAUTH` and `npm view` returned 404 from an unauthenticated
  host; scope ownership cannot be confirmed. Owner must confirm the name and
  scope.
- **Authentication/publication:** no npm publication yet (npm authentication/scope confirmation absent); GitHub Pages/Release workflows are ready for protected approval setup.
- **Mobile devices:** physical Android/iOS device runs, Expo custom development
  build/RN native module, M14 simulator/emulator runs, R8/minification device
  validation and real mobile runtime remain **Unverified**.
- **Manual review:** website automated static checks pass, but no manual browser/
  screen-reader review was recorded.
