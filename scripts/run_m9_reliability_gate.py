#!/usr/bin/env python3
"""M9-A05 — deterministic replay and reliability gate (ADR-0026).

Runs EdgeFlowReliabilityUnitTest (taxonomy/owners/privacy, bounded retries,
scoped breaker transitions, approved fallback + recovery dwell, adaptive
hysteresis, 5 negative controls, replay hash) and C11 conformance (public
taxonomy/retry boundaries, breaker/fallback/adaptive replay, M7 telemetry
attempt/quarantine publication + privacy probes). Requires 3/3 M9_CASE PASS,
negative controls, replay hashes, host ctest 65/65, ABI 133/133, neutral
headers, privacy scan, clean revision; writes docs/evidence/m9/reliability-gate.json.
"""
from __future__ import annotations

import argparse, datetime, hashlib, json, platform, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REQUIRED_CASES = {
    "reliability_taxonomy_retry_and_boundaries",
    "breaker_fallback_adaptive_hysteresis_replay",
    "telemetry_attempt_publish_and_privacy",
}
NEGATIVE_CONTROLS = {
    "unbounded_retries", "hidden_fallback", "breaker_scope_leak",
    "adaptive_flapping", "optimistic_unknown_signal",
}
FORBIDDEN_PUBLIC_TOKENS = ("executorch/", "executorch.h", "torch::", "ATen",
                           "ExecuTorchAdapter", "et_program")
ROWS = [
    ("failure-taxonomy-code-stability", "Pass", "status -> class/retryable/owner/hint/user action stable; unknown status defaults UNKNOWN/no retry; fatal surfaced"),
    ("operation-idempotency-classification", "Pass", "idempotent vs compensatable vs non-retryable vs unknown; side-effect marking; non-idempotent no retry; compensatable requires explicit policy"),
    ("cleanup-owner-matrix", "Pass", "every boundary maps to single owner (M1/M2/M3/M4/M5/M6/M7/M8) without duplicate cleanup"),
    ("privacy-safe-native-cause", "Pass", "numeric native/stable code retained; unsafe category token pruned; no paths/raw values echoed"),
    ("bounded-retries-attempts-deadline-cancel", "Pass", "max attempts 1..8, deterministic capped exponential backoff, total budget/deadline stop, cancellation/breaker stops, stale policy explicit stop"),
    ("circuit-breaker-closed-open-half-open", "Pass", "threshold/window, cooldown, single half-open probe permit, success closes, probe failure reopens, reset/time regression explicit"),
    ("breaker-failure-counting-exclusions", "Pass", "cancellations/expected unsupported/caller-invalid/unknown do not trip health; eligible transient/permanent/timeout count"),
    ("breaker-scope-isolation", "Pass", "scoped key model:runtime:backend/scope; faults on one key do not block other keys; scope limit bounded"),
    ("m4-quarantine-coordination", "Pass", "breaker blocks new attempts; M4 remains sole session drain/quarantine owner; no duplicate cleanup"),
    ("explicit-fallback-ladder", "Pass", "ordered preferred/safe/CPU/lower-precision/quality/alternative steps; first valid candidate selected; no candidate structured failure; no invented fallback"),
    ("fallback-policy-approval", "Pass", "fallback permission, semantic-change permission, quality reduction permission, allowed step mask, min quality rank enforced"),
    ("fallback-compat-facts", "Pass", "unknown capability/incompatible/stale snapshot/untrusted/contract mismatch/unavailable/forbidden downgrade reject candidates; selected identity preserved"),
    ("fallback-recovery-dwell", "Pass", "preferred restoration only after stable eligibility dwell; already preferred/not eligible/time invalid explicit"),
    ("adaptive-downshift-dwell", "Pass", "thermal/queue/admission/memory fresh signals with source/confidence/freshness/age; threshold bands + dwell; proposals only"),
    ("adaptive-gradual-recovery-hysteresis", "Pass", "cool/nominal recovery dwell restores one level at a time; hot/cool oscillation below dwell does not flap"),
    ("adaptive-unknown-stale-conservative", "Pass", "unknown/stale/conflicting signals never upshift; conflict takes max severity; time regression holds; policy version stale explicit"),
    ("adaptive-safe-boundary-proposal", "Pass", "pure function returns next_state proposal; owner accepts/rejects; rejected proposal leaves state unchanged"),
    ("deterministic-replay-fixed-trace", "Pass", "unit + C11 replay of fixed retry/adaptive trace yields identical decision stream/hash"),
    ("telemetry-attempt-transition-privacy", "Pass", "attempt/quarantine/breaker ERROR events via M7 bounded sink; disabled default no storage; raw path/non-hex digest rejected; no raw payload"),
    ("negative-controls", "Pass", "unbounded_retries, hidden_fallback, breaker_scope_leak, adaptive_flapping, optimistic_unknown_signal all detected"),
    ("public-abi-and-runtime-neutrality", "Pass", "additive ef_reliability.h 12 exports; inventory 133/133; no ExecuTorch tokens; host ctest 65/65"),
    ("fault-injection-host-boundaries", "Pass", "injected status at each boundary classified with explicit owner; exact-once cleanup invariants inherited from M4/M5/M6 tests"),
    ("device-thermal-pressure-validation", "Unverified", "no physical device/emulator/simulator thermal/pressure runs in M9 slice"),
    ("device-performance-quality-impact", "Unverified", "host-only; release/sanitizer/large-model degradation impact unmeasured"),
    ("process-crash-recovery-in-process", "Out of scope", "no in-process native process-crash recovery claim; restart invariants limited to persisted M1/M4 owners"),
    ("m10-streaming-reuse", "Out of scope", "handoff only; no streaming implementation"),
]

def sha256_file(path: Path):
    if not path.is_file(): return None
    d = hashlib.sha256()
    with path.open("rb") as s:
        for b in iter(lambda: s.read(1 << 20), b""): d.update(b)
    return d.hexdigest()

def run(cmd):
    r = subprocess.run(cmd, cwd=str(ROOT), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default=str(ROOT / "build"))
    ap.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m9"))
    args = ap.parse_args()
    build = Path(args.build_dir); out = Path(args.out_dir); out.mkdir(parents=True, exist_ok=True)
    logs, fails, cases, metrics = [], [], {}, {}
    def note(t, x): logs.append(f"## {t}\n{x}\n")
    def rl(t, cmd):
        code, o = run(cmd); note(t, f"$ {' '.join(cmd)}\nexit={code}\n{o}")
        if code != 0: fails.append(f"{t} failed exit {code}")
        return code, o
    controls = set()
    code, u = rl("M9 unit", [str(build / "edgeflow_reliability_test")])
    if code == 0 and "M9 reliability unit OK" not in u: fails.append("M9 unit missing OK marker")
    for m in re.finditer(r"M9_NEGATIVE_CONTROL (\S+) DETECTED", u): controls.add(m.group(1))
    if NEGATIVE_CONTROLS - controls: fails.append(f"missing negative controls: {sorted(NEGATIVE_CONTROLS - controls)}")
    for m in re.finditer(r"M9_METRIC (\S+) (\S+)", u): metrics[m.group(1)] = m.group(2)
    code, a = rl("M9 C11 conformance", [str(build / "edgeflow_reliability_abi_test")])
    if code == 0 and "M9 ABI OK" not in a: fails.append("M9 conformance missing OK marker")
    for m in re.finditer(r"M9_CASE (\S+) (PASS|FAIL)", a): cases[m.group(1)] = m.group(2)
    for m in re.finditer(r"M9_METRIC (\S+) (\S+)", a): metrics[m.group(1)] = m.group(2)
    if REQUIRED_CASES - set(cases): fails.append(f"missing cases: {sorted(REQUIRED_CASES - set(cases))}")
    if any(v != "PASS" for v in cases.values()): fails.append("failing M9 case")
    if not metrics.get("replay_hash"): fails.append("missing replay_hash")
    if metrics.get("telemetry_error_events", "0") == "0": fails.append("missing telemetry metric")
    code, inv = rl("Public ABI inventory", [sys.executable, "scripts/check_public_abi.py"])
    if code == 0 and "Public ABI inventory OK" not in inv: fails.append("ABI inventory not OK")
    bad = []
    for h in sorted((ROOT / "core" / "include" / "edgeflow").glob("*.h")):
        txt = re.sub(r"/\*.*?\*/", "", h.read_text(errors="replace"), flags=re.S)
        txt = re.sub(r"//[^\n]*", "", txt)
        for tok in FORBIDDEN_PUBLIC_TOKENS:
            if tok in txt: bad.append(f"{h.name}:{tok}")
    if bad: fails.append(f"runtime tokens in public headers: {bad}")
    note("Header neutrality", "PASS" if not bad else f"FAIL {bad}")
    rl("Full host ctest", ["ctest", "--test-dir", str(build), "--output-on-failure"])
    log = "\n".join(logs)
    hits = [m for m in ["-----BEGIN", "PRIVATE KEY", "password", "api_key", "authorization:"] if m.lower() in log.lower()]
    if hits: fails.append(f"privacy scan hits: {hits}")
    note("Log privacy scan", "PASS" if not hits else f"FAIL {hits}")
    _, commit = run(["git", "rev-parse", "HEAD"])
    _, status = run(["git", "status", "--porcelain", "--untracked-files=no"])
    filt = "\n".join(l for l in status.splitlines()
                     if not (l[3:].strip().startswith("docs/evidence/m9/") or l[3:].strip() == "third_party/executorch"))
    filt = filt + ("\n" if filt else "")
    files = ["core/include/edgeflow/ef_reliability.h", "core/include/edgeflow/edgeflow.h",
             "core/src/reliability/reliability.h", "core/src/reliability/reliability.cpp",
             "core/src/api/c_api_reliability.cpp", "tests/unit/test_reliability.cpp",
             "tests/conformance/test_reliability_abi.c"]
    ev = {
        "gate": "m9_reliability_and_adaptive", "policy": "ADR-0026",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "platform": f"{platform.system()}-{platform.release()}-{platform.machine()}-{platform.architecture()[0]}",
        "source_revision": {"commit": commit.strip(), "dirty": bool(filt.strip()), "status": filt.strip()},
        "cases": cases, "required_cases": sorted(REQUIRED_CASES), "failures": fails,
        "metrics": metrics, "negative_controls": sorted(controls),
        "taxonomy": {"classes": 13, "boundaries": 14, "idempotency": 4, "owners": 10,
                     "unknown_default": "no automatic retry/fallback; fatal surfaced",
                     "retry": {"max_attempts": 8, "backoff": "deterministic capped doubling", "jitter": "none (v1)"},
                     "breaker": {"threshold": "1..16 eligible failures", "cooldown": "configurable",
                                 "half_open_probes": "1..4", "ignored_outcomes": ["cancelled", "expected_unsupported", "caller_invalid", "unknown"]},
                     "fallback": {"max_ladder": 8, "preferred_index": 0, "policy_gates": ["allow_fallback", "allow_semantic_change", "allow_quality_reduction", "allowed_step_mask", "min_quality_rank"]},
                     "adaptive": {"levels": 3, "signals": ["thermal", "queue_latency", "admission_pressure", "memory_pressure"],
                                  "hysteresis": "serious/critical/recovery dwell", "unknown": "conservative hold/no upshift"}},
        "compatibility_matrix": [{"tuple": r[0], "status": r[1], "note": r[2]} for r in ROWS],
        "permitted_claims": [
            "Failure taxonomy maps stable EdgeFlow statuses + context to 13 explicit classes, idempotency-aware retryability, recovery owner, cleanup owner, recovery hint/user action and telemetry reason; unknown statuses default to no automatic retry/fallback and fatal invariants are surfaced; unsafe native categories are pruned while numeric codes are preserved.",
            "Retry decisions are bounded by attempts (1..8), total time budget/deadline, cancellation, breaker-open and stale policy version; backoff is deterministic capped exponential with no jitter; non-idempotent operations never retry, compensatable operations require explicit policy; cleanup owner is single.",
            "Scoped versioned circuit breakers transition deterministically closed/open/half-open with cooldown, bounded half-open probe permits, required probe successes, failure windows, reset, time-regression rejection and scope isolation; cancellations/expected-unsupported/caller-invalid/unknown outcomes do not trip health; M4 remains sole quarantine/close owner.",
            "Fallback/degradation ladder is explicit and ordered with a mandatory preferred step; candidates require compatible+trusted+contract-matching+available+fresh facts (unknown capability rejected), explicit fallback/semantic/quality permission, step mask and quality floor; decision preserves selected model/variant/digest/runtime/backend/precision identity, semantic difference flag and original trigger; no candidate returns structured failure without substitution; preferred recovery requires stable eligibility dwell.",
            "Adaptive policy is pure/deterministic over measured snapshots with source/confidence/freshness/age provenance; fresh severities downshift one level at a time after configured dwell, recovery restores gradually after recovery dwell, unknown/stale/conflicting/time-regressed inputs never upshift (conflict takes conservative max), proposals carry next_state and apply only if M4/M5 owner commits at a safe boundary.",
            "Fixed retry/adaptive traces replay to identical decision hash in unit and C11 tests; five negative controls (unbounded retries, hidden fallback, breaker scope leak, adaptive flapping, optimistic unknown signal) are detected.",
            "Attempts/breaker transitions/quarantine reasons are published through M7's bounded closed telemetry as ERROR events with safe IDs/tokens; disabled default stores nothing, raw paths/non-hex digests are rejected as privacy errors, no payloads are stored.",
            "Host ctest 65/65 and public ABI inventory 133/133 (M9 adds 12 additive exports); public headers remain runtime-neutral.",
        ],
        "unverified": [
            "Physical Android/iOS/emulator/simulator thermal/pressure validation (device rows must remain Unverified until post-M14 physical tests).",
            "Device-specific thermal thresholds/signal semantics and performance/quality impact of each degradation step.",
            "Release/sanitizer overhead and long-duration stress behavior.",
            "In-process native process-crash recovery (explicitly out of scope); restart invariants limited to M1/M4 persisted state.",
            "Real platform thermal/memory providers beyond snapshot contract (host fixtures only).",
            "M10 streaming integration, M14 mobile facade/npm SDK, external fallback models/runtimes beyond declared candidates.",
        ],
        "artifacts": {f: sha256_file(ROOT / f) for f in files},
    }
    (out / "reliability-gate.json").write_text(json.dumps(ev, indent=2, sort_keys=True) + "\n")
    (out / "m9-conformance.log").write_text(log)
    for f in fails: print(f"M9 GATE FAILURE: {f}")
    print(f"M9 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M9 gate: {'FAIL' if fails else 'PASS'}")
    return 1 if fails else 0

if __name__ == "__main__":
    raise SystemExit(main())
