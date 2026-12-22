# EdgeFlow release documentation (W15)

Public-distribution readiness for the **M14 host-verified SDK v2 pilot**. Nothing
in this directory claims that an artifact has been published. Current status:
**npm publication is BLOCKED**, GitHub Pages and GitHub Release workflows are
**prepared but not deployed/created**, and mobile binary channels remain blocked
by missing physical-device evidence and unresolved distribution ownership.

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
- **License:** package `license` is `UNLICENSED`; no repository `LICENSE` file.
  Owner must select and add a license. Public npm/Pages/Release publication is
  blocked until then.
- **Package identity:** `@harsimranjit2004/edgeflow-sdk` is proposed. npm
  `whoami` returned `ENEEDAUTH` and `npm view` returned 404 from an unauthenticated
  host; scope ownership cannot be confirmed. Owner must confirm the name and
  scope.
- **Authentication/publication:** no npm publication, GitHub Pages enablement or
  GitHub Release/tag creation was performed.
- **Mobile devices:** physical Android/iOS device runs, Expo custom development
  build/RN native module, M14 simulator/emulator runs, R8/minification device
  validation and real mobile runtime remain **Unverified**.
- **Manual review:** website automated static checks pass, but no manual browser/
  screen-reader review was recorded.
