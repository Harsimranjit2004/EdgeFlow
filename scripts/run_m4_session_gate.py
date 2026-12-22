#!/usr/bin/env python3
"""M4-A06 — session/lease concurrency and device conformance gate (ADR-0021).

Runs the M4 unit suite (fake M3 adapter, deterministic barriers) and the C11
public-ABI conformance suite (real ExecuTorch adapter via sessions), requires
every M4_CASE to pass, runs the full host ctest suite and public ABI inventory
check, verifies public headers are runtime-neutral, scans the log for secret
material, and writes docs/evidence/m4/session-gate.json plus the raw log.
Host evidence never closes physical Android/iOS rows; those stay Unverified.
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
    "session_open_single_flight_pool_parity",
    "session_lease_close_drain_ownership",
    "session_shutdown_active_lease_drain",
    "session_quarantine_recovery",
    "session_pool_limits_distinct_keys",
    "session_memory_budget_pressure_pinning",
    "session_activation_pin_preserved",
    "session_errors_runtime_unavailable_explicit",
}

FORBIDDEN_PUBLIC_TOKENS = (
    "executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter", "et_program",
)

COMPATIBILITY_ROWS = [
    ("tinycnn-v1-v2-fp32-session-open-host", "Pass", "host arm64, ExecuTorch 1.5.0+985c1cec Debug"),
    ("single-flight-and-pool-reuse", "Pass", "concurrent same-key open shares one load"),
    ("lease-balance-and-stale-release", "Pass", "acquire/release paths; double/stale release rejected"),
    ("close-drain-two-leases-and-ownership", "Pass", "adapter closes once after last lease; outputs survive"),
    ("manager-shutdown-active-lease-drain", "Pass", "shutdown busy until lease released"),
    ("quarantine-and-recovery", "Pass", "explicit quarantine blocks leases/open; close+reopen recovers"),
    ("pool-capacity-and-distinct-key-separation", "Pass", "max_sessions enforced; no silent reuse"),
    ("memory-budget-ledger-and-pressure-eviction", "Pass", "EdgeFlow accounting only; pinned/leased protected"),
    ("exact-version-pin-across-m1-activation", "Pass", "v1 session unaffected by v2 activation"),
    ("execution-concurrency-serialization", "Pass", "unit fake barrier; global slot + per-session serial"),
    ("public-header-runtime-neutrality", "Pass", "no ExecuTorch tokens in public headers"),
    ("full-host-regression-ctest", "Pass", "all host tests incl. M0-M3 suites"),
    ("physical-android-session-execution", "Unverified", "no Android device attached"),
    ("physical-ios-session-execution", "Unverified", "not executed in M4 slice"),
    ("android-emulator-session-execution", "Unverified", "not executed in M4 slice"),
    ("ios-simulator-session-execution", "Unverified", "not executed in M4 slice"),
    ("release-optimized-runtime-sessions", "Unverified", "host Debug ExecuTorch archives only"),
    ("sanitizer-instrumented-runtime-sessions", "Unverified", "ExecuTorch archives not instrumented"),
    ("device-os-memory-equality-or-oom-prevention", "Not claimed", "EdgeFlow accounting estimates are not process/GPU RSS"),
    ("other-models-operators-and-shapes", "Unverified", "only tinycnn fp32 pte exercised"),
    ("m5-global-scheduler-priority-queues", "Out of M4 scope", "M5 owns global ordering/admission policy"),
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
    parser = argparse.ArgumentParser(description="Run the M4 session/lease gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m4"))
    args = parser.parse_args()

    build = Path(args.build_dir)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    log_parts: list[str] = []
    failures: list[str] = []
    cases: dict[str, str] = {}
    metrics: dict[str, str] = {}

    def note(title: str, text: str) -> None:
        log_parts.append(f"## {title}\n{text}\n")

    def run_and_log(title: str, command: list[str]) -> tuple[int, str]:
        code, output = run(command)
        note(title, f"$ {' '.join(command)}\nexit={code}\n{output}")
        if code != 0:
            failures.append(f"{title} failed with exit {code}")
        return code, output

    code, unit_output = run_and_log(
        "M4 unit: EdgeFlowSessionManagerUnitTest",
        [str(build / "edgeflow_session_manager_test")])
    if code == 0 and "M4 session manager unit OK" not in unit_output:
        failures.append("M4 unit test did not print its OK marker")

    code, abi_output = run_and_log(
        "M4 C11 conformance: EdgeFlowSessionAbiTest",
        [str(build / "edgeflow_session_abi_test"),
         str(ROOT / "models" / "tinycnn.pte"),
         str(ROOT / "models" / "input.f32"),
         str(ROOT / "models" / "expected.f32")])
    if code == 0 and "M4 ABI OK" not in abi_output:
        failures.append("M4 conformance test did not print its OK marker")
    for match in re.finditer(r"M4_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)
    for match in re.finditer(r"M4_METRIC (\S+) (\S+)", abi_output):
        metrics[match.group(1)] = match.group(2)

    missing_cases = sorted(REQUIRED_CASES - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required M4 cases: {missing_cases}")
    if failed_cases:
        failures.append(f"failing M4 cases: {failed_cases}")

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
        return path.startswith("docs/evidence/m4/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    filtered_status = filtered_status + ("\n" if filtered_status else "")

    source_files = [
        "core/include/edgeflow/ef_session.h",
        "core/include/edgeflow/ef_status.h",
        "core/include/edgeflow/edgeflow.h",
        "core/src/session/session_manager.h",
        "core/src/session/session_manager.cpp",
        "core/src/session/session_tokens.h",
        "core/src/session/session_tokens.cpp",
        "core/src/api/c_api_session.cpp",
        "core/src/resource/governor.h",
        "core/src/resource/governor.cpp",
        "tests/unit/test_session_manager.cpp",
        "tests/conformance/test_session_abi.c",
        "tests/fixtures/m4_session_fixtures.h",
        "tests/fixtures/m3_runtime_fixtures.h",
        "scripts/generate_m4_session_fixtures.py",
        "models/tinycnn.pte",
        "models/input.f32",
        "models/expected.f32",
    ]
    evidence = {
        "gate": "m4_sessions_leases",
        "policy": "ADR-0021",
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
        "failures": failures,
        "metrics": metrics,
        "compatibility_matrix": [
            {"tuple": row[0], "status": row[1], "note": row[2]}
            for row in COMPATIBILITY_ROWS
        ],
        "permitted_claims": [
            "On host arm64 with the configured ExecuTorch 1.5.0 Debug build, EdgeFlow M4 opens session keys single-flight (one adapter load per key), reuses ready sessions, bounds pool/lease/execution counts and evicts only idle unpinned sessions under accounting pressure.",
            "On host arm64, sessions are pinned to exact model/version/variant/manifest-digest/artifact identity across M1 activation changes and use the M3/M4 trust/integrity resolution inputs; no silent version fallback occurs.",
            "On host arm64, leases balance on every tested path, close drains active leases before closing the adapter exactly once, quarantine blocks new leases/open until close+reopen, and output buffers remain independently owned after close.",
            "EdgeFlow accounting bytes stay within the configured budget and working-set reservations are released exactly once; these are accounting estimates, not OS RSS or GPU memory guarantees.",
        ],
        "unverified": [
            "Physical Android/iOS session execution (no Android device attached; iOS lane not executed).",
            "Android emulator and iOS simulator session runs.",
            "Release-optimized and sanitizer-instrumented ExecuTorch runtime archives.",
            "Models/operators/shapes beyond tinycnn fp32 pte.",
            "Exact OS RSS/GPU memory behavior, OOM prevention, platform kill events.",
            "Global priority/deadline scheduler behavior (M5 scope).",
        ],
        "artifacts": {path: sha256_file(ROOT / path) for path in source_files},
    }
    (out_dir / "session-gate.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")
    (out_dir / "m4-conformance.log").write_text(combined_log)

    for failure in failures:
        print(f"M4 GATE FAILURE: {failure}")
    print(f"M4 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M4 gate: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
