# W8 A05 — Final M0 Report and Go/No-Go

**State:** `done` — recommendation **No-Go for full M0** (physical-device rows Unverified)

## Deliverables

- `docs/m0/final-report.md` — identity block (revision, ABI, runtime, model/golden hashes, packages,
  toolchains), G1–G18 gate table with evidence links, metrics summary with method and limits, open
  defects/scope decisions/follow-ups, recommendation, artifact archive and reviewer reproduction
  commands.
- Evidence archive under `docs/evidence/w8/` (packet, emulator logs, simulator probe log, sanitizer
  core lane, conformance lanes).

## Acceptance criteria

- [x] Source/API/runtime/model/golden/package versions collected and frozen
- [x] One row per M0 gate (public-path real model, typed output, structured errors, W3 adapter, W4 compat, W5 resource, W6 host matrix, W7 mobile)
- [x] Every Pass links to command/run/log; Unverified rows have owner and reason; no Pass lacks execution evidence
- [x] Cold/warm/load + memory/counter metrics summarized with method and limits; no cross-device comparisons
- [x] Open defects, scope decisions, unsupported combinations and follow-up owners listed
- [x] Recommendation follows mandatory criteria: **No-Go** because G15/G16 (physical Android/iOS devices) are Unverified; scope-exception route documented, not implicitly requested
- [x] Report archived with stable names/hashes; W1–W7 contracts unchanged

## Recommendation in one line

Host gates Pass (45/45 ctest, conformance 11/11 × 4 lanes, host E2E golden within tolerance, 100-cycle
handle counters at baseline, sanitizer core 31/31), emulator/simulator bridge gates Pass; **No-Go for
full M0 until physical Android and iOS device evidence (and mobile ExecuTorch runtime E2E) exists.**
