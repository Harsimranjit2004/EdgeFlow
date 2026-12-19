# M14 — Packaging, CLI and Documentation

**State:** `planned`

SDK packaging, native integration, manifest tooling, examples and documentation.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | SDK Packaging |  | proposed |
| W2 | CLI and Manifest Tools |  | proposed |
| W3 | Android Integration |  | proposed |
| W4 | iOS Integration |  | proposed |
| W5 | React Native / Expo Integration |  | proposed |
| W6 | Documentation and Examples |  | proposed |

## What this milestone must contain

- One package per platform with the same semantic surface
- `edgeflow-inspect` can answer 'which model version produced this result'
- Every documented example is compiled in CI

## Exit criteria

- A consumer builds against the packaged headers only
- Manifest tooling round-trips a real artifact
- Docs snippets are compiled, not copied

## Pointers

- Roadmap: [../ROADMAP.md](../ROADMAP.md)
- Design material: `docs/reference/`
- Code graph: `graphify query "<question>"` from the repository root
