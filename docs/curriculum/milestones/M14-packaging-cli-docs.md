# M14 — Packaging, CLI and Documentation

**State:** `done` as host-verified SDK v2 pilot slice (ADR-0028, 2026-12-22); physical Android/iOS device, Expo dev build, registry publication Unverified — universal mobile release NO-GO

SDK packaging, native integration, manifest tooling, examples and documentation.

## Workshops

| Workshop | Subject | Assignments | Status |
|---|---|---|---|
| W1 | SDK Packaging | A01–A05 | done host (device/registry Unverified) |
| W2 | CLI and Manifest Tools | A06 | done host |
| W3 | Android Integration | A02 | host JVM/AAR done; device Unverified |
| W4 | iOS Integration | A03 | host Swift/xcframework done; device Unverified |
| W5 | React Native / Expo Integration | A04 | host tests done; dev build Unverified |
| W6 | Documentation and Examples | A07–A08 | done host (18-page website + gate) |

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

## Implemented package (2026-12-22)
* ADR-0028; canonical surface `bindings/contract/public-surface.v2.json` (SDK 2.0.0, C ABI v1 151 exports, 20 status codes, 11 capability rows); release manifest `bindings/release/sdk-manifest.json`.
* Bindings: Android Kotlin 2.0.0 + JNI/AAR (151-symbol ELF), iOS Swift 2.0.0 + 3-slice xcframework (151 symbols), React Native TS 2.0.0 (19 host tests); all status codes 0–19 + SDK info/capability report parity.
* CLI: `edgeflow_cli` (edgeflow.cli.v1) reuses core canonical manifest parser/digest/SHA-256; fixtures + stable exit codes.
* Website: `developer-website/` 18 offline pages, 21 verified/proposed/unverified labeled code samples, local CSS/JS, accessibility/contrast/link checks.
* Gate: `scripts/run_m14_release_gate.py` (16/16 host checks, evidence `docs/evidence/m14/`); report/matrix `docs/m14/`.
* Unverified/Out of scope: physical Android/iOS devices, Expo custom dev build/RN native module, M14 emulator/simulator runs, registry publication, R8/minification device validation, manual browser/screen-reader review, M1–M10 language facades (gated), real mobile runtime, zero-copy, M11–M13, Flutter/Unity/Python SDK targets.
