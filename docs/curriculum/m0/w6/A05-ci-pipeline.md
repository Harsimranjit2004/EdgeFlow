# W6 A05 — CI Pipeline, Artifacts and Reporting

**State:** `done`

Automate the reproducible host gates and retain evidence to diagnose failures and reproduce the build.

## Workflow (`.github/workflows/host-ci.yml` — ADR-0010 D10–D11)

| Job | Runner | Steps |
|---|---|---|
| `unit-only` | `ubuntu-latest` | checkout → `host_identity.sh` → `cmake -DEDGEFLOW_STANDALONE_CORE=ON` → build → `run_host_gates.sh --gate standalone` → upload `unit-only-logs` |
| `host-matrix` | self-hosted, label `edgeflow-host` | checkout (submodules) → identity → `verify_fixtures.py` → `run_host_matrix.sh --lane all` → upload logs `if: always()` |

Triggers: push to `main`, pull requests, `workflow_dispatch`. `permissions: contents: read`.

Why self-hosted for the matrix: ExecuTorch archives, `.venv` (torch) and `models/*` fixtures are local,
gitignored inputs. The hosted job covers the dependency-free core (30 tests); the self-hosted job covers
the full four-lane matrix (40 tests each).

## Reporting / artifacts

Every job reports and uploads: source revision + dirty state, OS/arch, compiler and CMake/Ninja
versions, actual Python/torch, ExecuTorch commit, configure/build/test commands, CTest-discovered test
list, cache dependency summary, fixture hashes, exit status, logs. Failure logs keep the first
actionable compiler/test/sanitizer output (configure log tail, build log tail, ctest `--output-on-failure`).

## Reproduction

Take the artifact's `identity.txt` and `cache-summary.txt`, check out the recorded git revision, run the
recorded configure/build/test commands (or `scripts/run_host_matrix.sh --lane <lane>`), and compare the
test list with `test-list.txt`.

## Acceptance criteria

- [x] Workflow YAML parses; jobs `unit-only`, `host-matrix`; `if: always()` artifact upload
- [x] Hosted unit-only job needs no ET/Python/fixtures (standalone gate verified locally 30/30)
- [x] Matrix job runs the four clean lanes and uploads per-lane logs (verified locally: 40/40 each)
- [x] Extended stress kept manual (1,000 fresh processes; not a same-process leak test)
- [x] Host results explicitly not device validation; device exclusions documented in `docs/ci/host-ci.md`

## Unresolved

- Linux self-hosted runner provisioning (ET archives or building ET in CI) is not done in this session.
- The hosted runner path is unexercised here; workflow syntax was validated and each step was executed
  locally (standalone configure/build/gate).
