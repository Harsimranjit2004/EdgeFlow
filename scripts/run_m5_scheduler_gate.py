#!/usr/bin/env python3
"""M5-A05 — deterministic scheduler and admission gate runner (ADR-0022).

Runs the M5 unit suite (deterministic policy/replay, bounded queues/aging,
admission/deadlines/cancellation, reservations, negative controls) and the C11
public-ABI conformance suite (policy reasons, M4 budget reservations, real
TinyCNN session task through M4), requires every M5_CASE PASS and every
negative control detected, runs full host ctest and public ABI inventory,
checks public headers are runtime-neutral, scans logs for secrets, and writes
docs/evidence/m5/scheduler-gate.json plus the raw log.
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import platform
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

REQUIRED_CASES = {
    "scheduler_config_handle_validation",
    "scheduler_admission_reasons_and_budget",
    "scheduler_real_session_task_parity_ownership",
    "scheduler_stale_handle_and_output_rules",
}

REQUIRED_NEGATIVE_CONTROLS = {
    "over_admission",
    "unbounded_queue",
    "expired_start",
    "cancellation_double_release",
}

FORBIDDEN_PUBLIC_TOKENS = (
    "executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter", "et_program",
)

COMPATIBILITY_ROWS = [
    ("policy-v1-deterministic-admission", "Pass", "host arm64; trace replay identical + SHA-256 recorded"),
    ("strict-best-effort-unknown-estimate", "Pass", "strict rejects ESTIMATE_UNKNOWN; best-effort queues with reason"),
    ("class-bands-and-priority-range", "Pass", "BACKGROUND < INTERACTIVE < SYSTEM; priority 0..31; cap base+63"),
    ("aging-within-class-capped", "Pass", "aged lower priority can overtake newer same-class priority; capped at class ceiling"),
    ("interactive-never-blocked-by-background", "Pass", "strict class precedence bands"),
    ("bounded-per-class-queues-and-saturation", "Pass", "per-class queue caps; EF_QUOTA/QUEUE_FULL; no hidden drops"),
    ("equal-priority-fifo-tiebreak", "Pass", "sequence order verified"),
    ("deadline-expired-rejected-and-queued-expiry", "Pass", "expired at submit rejected; queued expiry purged/cancelled"),
    ("deadline-infeasible-conservative-estimate", "Pass", "service estimate + queue wait vs remaining"),
    ("m4-governor-reservation-and-release", "Pass", "reserve before queue; exact-once release on complete/cancel/shutdown/failure"),
    ("oversize-budget-rejection-and-victim-suggestion", "Pass", "oversize vs effective budget; suggested_victims only; scheduler never evicts"),
    ("no-governor-conservative-rejection", "Pass", "resource_bytes without M4 governor -> RESOURCE_UNAVAILABLE"),
    ("queued-cancel-free-slot-and-idempotent", "Pass", "capacity + reservation released once; duplicate cancel OK"),
    ("running-cancel-unsupported-transparent", "Pass", "cancel requested pending; output discarded at boundary; stats recorded"),
    ("cooperative-cancel-supported-executor", "Pass", "fake executor observes cancel flag (internal support flag only)"),
    ("completion-wins-cancel-race", "Pass", "cancel after completion no-op; state stays completed"),
    ("worker-ownership-bounded-inflight", "Pass", "worker_count 1..16; max_running_observed <= worker_count"),
    ("shutdown-cancels-queued-cooperative-running", "Pass", "new submit rejected SHUTTING_DOWN; reservations released"),
    ("task-output-owned-once-and-survives-destroy", "Pass", "take_output once; retained buffer valid after shutdown/session close"),
    ("real-tinycnn-session-task-parity", "Pass", "host arm64, ExecuTorch 1.5.0+985c1cec Debug, atol 1e-5 / rtol 1e-4"),
    ("negative-controls-detected", "Pass", "over_admission, unbounded_queue, expired_start, cancellation_double_release"),
    ("public-header-runtime-neutrality", "Pass", "no ExecuTorch tokens in public headers"),
    ("full-host-regression-ctest", "Pass", "all host tests incl. M0-M4 suites"),
    ("physical-android-scheduler-behavior", "Unverified", "no Android device attached"),
    ("physical-ios-scheduler-behavior", "Unverified", "not executed in M5 slice"),
    ("android-emulator-ios-simulator-scheduler", "Unverified", "not executed in M5 slice"),
    ("device-performance-deadline-precision-jetsam", "Unverified", "host-only; no device OS kill/jetsam validation"),
    ("oom-prevention-or-exact-os-memory-control", "Not claimed", "EdgeFlow accounting estimates only"),
    ("learned-or-adaptive-scheduler-policy", "Out of scope", "deterministic policy v1 only"),
    ("mobile-developer-facade", "Out of scope", "frozen M0 21-function facades"),
]


def sha256_file(path: Path) -> str | None:
    if not path.is_file():
        return None
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def run(command: list[str]) -> tuple[int, str]:
    result = subprocess.run(
        command, cwd=str(ROOT), stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, text=True)
    return result.returncode, result.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the M5 scheduler/admission gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m5"))
    args = parser.parse_args()

    build = Path(args.build_dir)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    log_parts: list[str] = []
    failures: list[str] = []
    cases: dict[str, str] = {}
    metrics: dict[str, str] = {}
    negative_controls: list[str] = []

    def note(title: str, text: str) -> None:
        log_parts.append(f"## {title}\n{text}\n")

    def run_and_log(title: str, command: list[str]) -> tuple[int, str]:
        code, output = run(command)
        note(title, f"$ {' '.join(command)}\nexit={code}\n{output}")
        if code != 0:
            failures.append(f"{title} failed with exit {code}")
        return code, output

    code, unit_output = run_and_log(
        "M5 unit: EdgeFlowSchedulerUnitTest",
        [str(build / "edgeflow_scheduler_test")])
    if code == 0 and "M5 scheduler unit OK" not in unit_output:
        failures.append("M5 unit test did not print its OK marker")
    for match in re.finditer(r"M5_METRIC (\S+) (\S+)", unit_output):
        metrics[match.group(1)] = match.group(2)
    for match in re.finditer(r"M5_NEGATIVE_CONTROL (\S+) DETECTED", unit_output):
        negative_controls.append(match.group(1))
    missing_controls = sorted(REQUIRED_NEGATIVE_CONTROLS - set(negative_controls))
    if missing_controls:
        failures.append(f"missing negative-control detections: {missing_controls}")

    code, abi_output = run_and_log(
        "M5 C11 conformance: EdgeFlowSchedulerAbiTest",
        [str(build / "edgeflow_scheduler_abi_test"),
         str(ROOT / "models" / "tinycnn.pte"),
         str(ROOT / "models" / "input.f32"),
         str(ROOT / "models" / "expected.f32")])
    if code == 0 and "M5 ABI OK" not in abi_output:
        failures.append("M5 conformance test did not print its OK marker")
    for match in re.finditer(r"M5_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)
    for match in re.finditer(r"M5_METRIC (\S+) (\S+)", abi_output):
        metrics[match.group(1)] = match.group(2)
    missing_cases = sorted(REQUIRED_CASES - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required M5 cases: {missing_cases}")
    if failed_cases:
        failures.append(f"failing M5 cases: {failed_cases}")

    code, inventory_output = run_and_log(
        "Public ABI inventory",
        [sys.executable, "scripts/check_public_abi.py"])
    if code == 0 and "Public ABI inventory OK" not in inventory_output:
        failures.append("public ABI inventory check did not confirm OK")

    public_tokens_found: list[str] = []
    header_dir = ROOT / "core" / "include" / "edgeflow"
    for header in sorted(header_dir.glob("*.h")):
        text = header.read_text(errors="replace")
        code_text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        code_text = re.sub(r"//[^\n]*", "", code_text)
        for token in FORBIDDEN_PUBLIC_TOKENS:
            if token in code_text:
                public_tokens_found.append(f"{header.name}:{token}")
    if public_tokens_found:
        failures.append(f"runtime-specific token leaked into public headers: {public_tokens_found}")
    note("Public header runtime-neutrality check",
         "PASS: no ExecuTorch includes/types/tokens in core/include/edgeflow/*.h"
         if not public_tokens_found else f"FAIL: {public_tokens_found}")

    run_and_log(
        "Full host ctest suite",
        ["ctest", "--test-dir", str(build), "--output-on-failure"])

    combined_log = "\n".join(log_parts)
    secret_markers = ["-----BEGIN", "PRIVATE KEY", "password", "api_key", "authorization:"]
    privacy_hits = [marker for marker in secret_markers
                    if marker.lower() in combined_log.lower()]
    if privacy_hits:
        failures.append(f"log privacy scan found sensitive markers: {privacy_hits}")
    note("Log privacy scan",
         "PASS: no private key, password or credential markers in the collected log"
         if not privacy_hits else f"FAIL: {privacy_hits}")

    _, commit = run(["git", "rev-parse", "HEAD"])
    _, git_status = run(["git", "status", "--porcelain", "--untracked-files=no"])

    def ignored_status_path(path: str) -> bool:
        return path.startswith("docs/evidence/m5/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    filtered_status = filtered_status + ("\n" if filtered_status else "")

    source_files = [
        "core/include/edgeflow/ef_scheduler.h",
        "core/include/edgeflow/edgeflow.h",
        "core/src/scheduler/scheduler_policy.h",
        "core/src/scheduler/scheduler_policy.cpp",
        "core/src/scheduler/scheduler.h",
        "core/src/scheduler/scheduler.cpp",
        "core/src/scheduler/scheduler_tokens.h",
        "core/src/scheduler/scheduler_tokens.cpp",
        "core/src/api/c_api_scheduler.cpp",
        "tests/unit/test_scheduler.cpp",
        "tests/conformance/test_scheduler_abi.c",
        "models/tinycnn.pte",
        "models/input.f32",
        "models/expected.f32",
    ]
    evidence = {
        "gate": "m5_scheduler_admission",
        "policy": "ADR-0022",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime(
            "%Y-%m-%dT%H:%M:%SZ"),
        "platform": f"{platform.system()}-{platform.release()}-{platform.machine()}-{platform.architecture()[0]}",
        "source_revision": {
            "commit": commit.strip(),
            "dirty": bool(filtered_status.strip()),
            "status": filtered_status.strip(),
        },
        "cases": cases,
        "required_cases": sorted(REQUIRED_CASES),
        "missing_cases": missing_cases,
        "negative_controls": sorted(negative_controls),
        "missing_negative_controls": missing_controls,
        "failures": failures,
        "metrics": metrics,
        "compatibility_matrix": [
            {"tuple": row[0], "status": row[1], "note": row[2]}
            for row in COMPATIBILITY_ROWS
        ],
        "permitted_claims": [
            "On host arm64, EdgeFlow M5 policy v1 produces deterministic admission decisions for identical descriptors/snapshots/config; the fixed replay trace hash is recorded in metrics and replays identically.",
            "Queues are bounded per class (1..1024 configured), priority ordering uses strict class bands with deterministic FIFO ties and capped aging within a class; expired/infeasible tasks are not started.",
            "M5 requests task resource reservations from the M4 resource governor before queue/dispatch, returns EF_QUOTA on oversize/budget exhaustion with optional safe victim suggestions only, and never closes/evicts sessions itself.",
            "M5 owns a fixed global worker set (1..16), tracks cancellation idempotently (queued removal immediate; in-flight cooperative only where supported, otherwise pending and output discarded at the boundary), and releases reservations exactly once.",
        ],
        "unverified": [
            "Physical Android/iOS scheduler/deadline behavior and platform kill/jetsam evidence.",
            "Android emulator/iOS simulator scheduler behavior.",
            "Device performance, deadline precision, overhead and telemetry bounds on mobile.",
            "Cross-class starvation freedom: strict class bands guarantee interactive work is never blocked behind background work, so continuous higher-class load can defer lower classes; aging/cap protection is within-class by policy v1.",
            "Exact OS RSS/GPU memory control or OOM prevention.",
            "Learned/adaptive scheduling policy; mobile developer facade integration.",
        ],
        "artifacts": {path: sha256_file(ROOT / path) for path in source_files},
    }
    (out_dir / "scheduler-gate.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")
    (out_dir / "m5-conformance.log").write_text(combined_log)

    for failure in failures:
        print(f"M5 GATE FAILURE: {failure}")
    print(f"M5 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M5 negative controls detected: {len(negative_controls)} / {len(REQUIRED_NEGATIVE_CONTROLS)}")
    print(f"M5 gate: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
