# W15-A06 — Package Discovery and Repository Metadata

## Official public URLs (proposed until Pages/npm publication)
- Repository: `https://github.com/Harsimranjit2004/EdgeFlow`
- Developer website (GitHub Pages, not deployed yet):
  `https://harsimranjit2004.github.io/EdgeFlow/`
- npm package (not published): `@harsimranjit2004/edgeflow-sdk@2.0.0`
- Issues: `https://github.com/Harsimranjit2004/EdgeFlow/issues`

## Package metadata (`bindings/react-native/package.json`)
- name `@harsimranjit2004/edgeflow-sdk` (proposed, not published), version `2.0.0`
- license `UNLICENSED` (blocker), homepage Pages URL, repository directory
  `bindings/react-native`, bugs URL, keywords, author, Node `>=20`,
  public access + provenance publishConfig, files restricted to
  `dist/src` JS/d.ts + README (+ LICENSE when licence is added)
- peerDependency `react-native >=0.76` optional (custom development build required;
  Expo Go unsupported for custom native modules)
- scripts: build, typecheck, test, prepack, prepublishOnly

## README/website consistency
- Package README, release notes, website footer/banner and `package.html` all show:
  host-verified pilot warning, exact package name, "not yet published",
  license blocker and the missing device check list.
- Website: 19 pages with per-page pilot banner, canonical/OG metadata, sitemap.xml,
  robots.txt, .nojekyll, local assets only.
- No public page claims published npm/Pages/Release status or universal mobile
  support.
- Reference demo package: `examples/sdk-demo/` (`@harsimranjit2004/edgeflow-sdk-demo`, private, not published) exercises every public SDK v2 export/method with a host mock; it depends on local `file:../../bindings/react-native` until npm publication is approved.
- Repository description/homepage/topics should be set to the pilot wording and
  Pages URL only after Pages deployment and owner approval (see
  `docs/releases/channels.md`).

## Suggested GitHub repository metadata (apply after approval)
- Description: "EdgeFlow SDK v2 host-verified pilot — on-device ML orchestration over a frozen C ABI v1 (151 exports). Physical-device checks Unverified."
- Homepage: `https://harsimranjit2004.github.io/EdgeFlow/`
- Topics: `edgeflow`, `on-device-ml`, `react-native`, `expo`, `c-abi`, `inference`, `pilot`
