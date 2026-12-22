# W15 — Public Distribution, Documentation Hosting, and Package Discovery

**State:** host release pipeline/readiness prepared; **public distribution BLOCKED** (ADR-0029, 2026-12-22).
Package `@harsimranjit2004/edgeflow-sdk@2.0.0` is proposed/not published; repository has no LICENSE (`UNLICENSED`) and npm auth/scope ownership is unconfirmed. GitHub Pages and GitHub Release workflows are prepared but not executed; Android/iOS binary publication is blocked by missing device gates. Reference demo package `examples/sdk-demo/` exercises every public SDK v2 export/method with a host mock adapter (private, not published).

- Curriculum: `docs/curriculum/w15/` A01–A08
- Release docs: `docs/releases/`
- Config: `bindings/release/channels.json`, `bindings/release/sdk-manifest.json`
- Gate: `python3 scripts/run_w15_release_gate.py` (evidence `docs/evidence/w15/`)
- Rollback: previous exact package version/checksum; draft release deletion/immutable tags; Pages redeploy/disable; manifest/runtime pins unchanged.
