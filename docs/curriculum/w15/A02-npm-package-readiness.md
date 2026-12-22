# W15-A02 — npm Package Readiness
**Status:** metadata/tarball audited; not publish-ready (ADR-0029).
- `bindings/react-native/package.json`: proposed name, 2.0.0, license `UNLICENSED`, homepage/repository/bugs/keywords/author/engines, public+provenance publishConfig, files limited to `dist/src/**/*.js`, `dist/src/**/*.d.ts`, `README.md`; prepack builds; prepublishOnly runs tests.
- README rewritten for public pilot: "not yet published", package identity/license proposed, exact missing device checks, Expo dev-build requirement, verified M0 usage, gated M1–M10 methods, license blocker.
- Tarball audited by `scripts/build_w15_release_assets.py`: contains only README.md, package.json, dist/src index/native/types .js+.d.ts; no src/test/maps/node_modules/secrets; no LICENSE included (normal npm omission until license added) → blocker recorded. Checksums and release manifest produced per run; publication remains blocked until owner license/name approval and npm auth.
