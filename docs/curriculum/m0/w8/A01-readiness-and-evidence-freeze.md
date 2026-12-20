# W8 A01 — Readiness and Evidence Freeze

**State:** `done`

Freeze the M0 acceptance scope, supported matrix, artifacts, versions and evidence sources before the
end-to-end run.

## Deliverables

- `docs/decisions/ADR-0015-m0-integration-gate.md` — frozen ABI v1 (21 `ef_*`), model sha256
  `b1b35f77…`, input/golden hashes, tolerance `atol=1e-5 rtol=1e-4`, ExecuTorch `985c1cec`, public-path
  rule, handle-counter rule, status vocabulary (Pass / Fail / Unverified / N/A), no-drift rule,
  go/no-go rule.
- `docs/m0/gate-matrix.md` — G1–G18 claims with exact evidence, environment, owner and frozen status.

## Acceptance criteria

- [x] Gate matrix lists every required claim with owner and environment (host / emulator / simulator / device)
- [x] ABI, model, fixtures, tolerance, runtime revision and toolchain versions frozen
- [x] Public API path confirmed (C11 client over `ef_*`; standalone runner is reference only)
- [x] W1–W7 unresolved items inventoried and classified (blocking vs follow-up)
- [x] Baseline commands and device identifiers recorded (non-sensitive AVD names, simulator name)
- [x] Status vocabulary and Go/No-Go rule defined
- [x] Fixture regeneration prohibited without a new baseline
