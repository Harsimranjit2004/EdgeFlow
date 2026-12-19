# Reference design material (vendored)

These are upstream EdgeFlow design documents, copied here so the repository is self-contained while the
roadmap is being executed. They are **PROPOSED** material, not implemented behaviour, and they are not
normative for the code in `core/` — the code and its tests are.

Source: the project research archive (`EdgeFlow-FINAL-handoff/`), specifically:

| Vendored path | Original | Used by |
|---|---|---|
| `architecture/api-design.md` | architecture/api-design.md | W2 A09–A12 |
| `architecture/component-architecture.md` | architecture/component-architecture.md | A04, M0–M3 |
| `architecture/memory-ownership.md` | architecture/memory-ownership.md | A08 |
| `architecture/lifecycle-model.md` | architecture/lifecycle-model.md | A06, M1 |
| `architecture/data-plane.md` | architecture/data-plane.md | A07, A08, M6 |
| `architecture/control-plane.md` | architecture/control-plane.md | M1, M3 |
| `architecture/threading-model.md` | architecture/threading-model.md | A10, M4, M5 |
| `architecture/dependency-graph.md` | architecture/dependency-graph.md | M3 |
| `architecture/execution-architecture.md` | architecture/execution-architecture.md | A10, M6 |
| `architecture/package-architecture.md` | architecture/package-architecture.md | A02, A11, M14 |
| `modules/05-predictor-management/DESIGN.md` | modules/05-predictor-management/DESIGN.md | A09 |
| `modules/03-model-contracts-data/DESIGN.md` | modules/03-model-contracts-data/DESIGN.md | M8 |
| `modules/02-runtime-abstraction/ANALYSIS.md` | modules/02-runtime-abstraction/ANALYSIS.md | M3 |
| `final/IMPLEMENTATION_ROADMAP.md` | final/IMPLEMENTATION_ROADMAP.md | ROADMAP.md |
| `testing/test-strategy.md` | testing/test-strategy.md | A12 |
| `decisions/architecture-decisions/ADR-0202-runtime-abstraction-constraint-sets.md` | decisions/… | M3 |

Rules for this directory:

1. Do not edit a vendored file to match the implementation. If code and design disagree, that is a
   decision to record in a new ADR under `docs/decisions/`, not a quiet edit here.
2. When an upstream document is superseded, delete it here rather than leaving two truths.
3. Everything in this directory is excluded from CTest and from the build.
