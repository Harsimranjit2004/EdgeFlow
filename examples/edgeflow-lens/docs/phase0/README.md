# EdgeFlow Lens — Phase 0 research & design

**Status: Phase 0 deliverables complete; implementation awaits review/approval.**
No large-scale app implementation is started in this phase, per the project brief.

Read in order:
1. [Product requirements](docs/01-product-requirements.md)
2. [Repository capability audit](docs/02-repository-capability-audit.md)
3. [System architecture](docs/03-system-architecture.md)
4. [Feature-to-model matrix](docs/04-feature-model-matrix.md)
5. [Model research & licensing](docs/05-model-research-licensing.md)
6. [Model manifest spec](docs/06-model-manifest-spec.md)
7. [EdgeFlow integration architecture](docs/07-edgeflow-integration-architecture.md)
8. [Platform integration plan](docs/08-platform-integration-plan.md)
9. [UI/UX design specification](docs/09-ui-ux-design-spec.md)
10. [Phased roadmap](docs/10-phased-roadmap.md)
11. [Performance & memory budget](docs/11-performance-memory-budget.md)
12. [Privacy & security design](docs/12-privacy-security-design.md)
13. [Test & acceptance criteria](docs/13-test-acceptance-criteria.md)
14. [Risks & unresolved decisions](docs/14-risks-open-decisions.md)

Key finding: the real published SDK `@harsimranjit/edgeflow-sdk@2.2.0` ships a working iOS
native M0 facade and a bundled FaceMesh reference camera view, while M1–M10 JS bindings remain
gated and no Android native module ships. The product must be built around that truth, with
platform-native fallbacks clearly labeled and EdgeFlow integration expanding only as public
SDK APIs ship.