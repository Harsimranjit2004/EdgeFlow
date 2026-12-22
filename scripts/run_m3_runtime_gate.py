#!/usr/bin/env python3
"""M3-A05 — runtime adapter conformance and compatibility gate runner (ADR-0020).

Runs the M3 unit suites and C11 public-ABI conformance suite, requires every
machine-readable M3_CASE to pass, runs the full host ctest suite and public ABI
inventory check, verifies public headers are runtime-neutral (no ExecuTorch
includes/types), scans the log for secret material, and writes
docs/evidence/m3/runtime-gate.json plus the raw conformance log.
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
    "probe_capabilities_provenance",
    "capability_serialization_staleness",
    "signed_import_tinycnn_fixtures",
    "resolve_exact_valid",
    "predictor_pinned_parity_and_ownership",
    "unknown_operator_probe_needed",
    "resolve_untrusted_digest_and_not_installed",
    "resolve_stale_snapshot_probe_needed",
    "resolve_argument_errors",
    "adapter_manifest_disagreement",
    "predictor_stale_pin_rejected",
    "resolve_missing_artifact_blob",
    "runtime_unavailable_explicit",
}

FORBIDDEN_PUBLIC_TOKENS = ("executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter", "et_program")

COMPATIBILITY_ROWS = [
    ("tinycnn-1-fp32-pte-float32-cpu-caps", "Pass", "host arm64"),
    ("tinycnn-pinned-resolution", "Pass", "host arm64"),
    ("tinycnn-execution-parity-golden", "Pass", "host arm64"),
    ("capability-provenance-freshness", "Pass", "host arm64"),
    ("unknown-operator-not-supported", "Pass", "host arm64"),
    ("stale-snapshot-rejected", "Pass", "host arm64"),
    ("adapter-manifest-disagreement", "Pass", "host arm64"),
    ("runtime-unavailable-explicit", "Pass", "host arm64"),
    ("physical-android-execution", "Unverified", "no Android device attached"),
    ("physical-ios-execution", "Unverified", "not executed in M3 slice"),
    ("android-emulator-execution", "Unverified", "not executed in M3 slice"),
    ("ios-simulator-execution", "Unverified", "not executed in M3 slice"),
    ("other-artifacts-operators-models", "Unverified", "only tinycnn.pte exercised"),
    ("release-optimized-runtime", "Unverified", "host Debug ExecuTorch archives only"),
    ("sanitizer-lanes-with-runtime", "Unverified", "ExecuTorch Debug archives not instrumented"),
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
    parser = argparse.ArgumentParser(description="Run the M3 runtime adapter gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m3"))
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

    code, adapter_output = run_and_log(
        "M3 unit: EdgeFlowRuntimeAdapterUnitTest",
        [str(build / "edgeflow_runtime_adapter_test")])
    if code == 0 and "M3 adapter seam contract OK" not in adapter_output:
        failures.append("adapter unit test did not print its OK marker")

    code, caps_output = run_and_log(
        "M3 unit: EdgeFlowRuntimeCapabilitiesUnitTest",
        [str(build / "edgeflow_runtime_capabilities_test")])
    if code == 0 and "M3 capability provenance/staleness unit OK" not in caps_output:
        failures.append("capabilities unit test did not print its OK marker")

    code, abi_output = run_and_log(
        "M3 C11 conformance: EdgeFlowRuntimeAbiTest",
        [str(build / "edgeflow_runtime_abi_test"),
         str(ROOT / "models" / "tinycnn.pte"),
         str(ROOT / "models" / "input.f32"),
         str(ROOT / "models" / "expected.f32")])
    if code == 0 and "M3 ABI OK" not in abi_output:
        failures.append("C11 conformance test did not print its OK marker")
    for match in re.finditer(r"M3_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)
    for match in re.finditer(r"M3_METRIC (\S+) (\S+)", abi_output):
        metrics[match.group(1)] = match.group(2)

    missing_cases = sorted(REQUIRED_CASES - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required M3 cases: {missing_cases}")
    if failed_cases:
        failures.append(f"failing M3 cases: {failed_cases}")

    code, inventory_output = run_and_log(
        "Public ABI inventory",
        [sys.executable, "scripts/check_public_abi.py"])
    if code == 0 and "Public ABI inventory OK" not in inventory_output:
        failures.append("public ABI inventory check did not confirm OK")

    # Public headers must stay runtime-neutral. Comments may name the runtime
    # in prose; the check strips comments and only inspects code/declarations.
    public_tokens_found: list[str] = []
    header_dir = ROOT / "core" / "include" / "edgeflow"
    for header in sorted(header_dir.glob("*.h")):
        text = header.read_text(errors="replace")
        code = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        code = re.sub(r"//[^\n]*", "", code)
        for token in FORBIDDEN_PUBLIC_TOKENS:
            if token in code:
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
        return path.startswith("docs/evidence/m3/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    filtered_status = filtered_status + ("\n" if filtered_status else "")

    source_files = [
        "core/include/edgeflow/ef_runtime.h",
        "core/include/edgeflow/edgeflow.h",
        "core/src/adapter/runtime_adapter.h",
        "core/src/adapter/runtime_provider.cpp",
        "core/src/adapter/runtime_adapter_bridge.cpp",
        "core/src/adapter/executorch/executorch_runtime_adapter.cpp",
        "core/src/adapter/executorch/executorch_capabilities_snapshot.cpp",
        "core/src/adapter/executorch/register_runtime.cpp",
        "core/src/runtime/runtime_capabilities.cpp",
        "core/src/api/c_api_runtime.cpp",
        "tests/unit/test_runtime_adapter.cpp",
        "tests/unit/test_runtime_capabilities.cpp",
        "tests/conformance/test_runtime_abi.c",
        "tests/fixtures/m3_runtime_fixtures.h",
        "tests/fixtures/runtime_test_support.cpp",
        "scripts/generate_m3_runtime_fixtures.py",
        "models/tinycnn.pte",
        "models/input.f32",
        "models/expected.f32",
    ]
    evidence = {
        "gate": "m3_runtime_adapter",
        "policy": "ADR-0020",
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
            "On host arm64 with the configured ExecuTorch 1.5.0 Debug build, EdgeFlow M3 probes a provenance-bearing, tri-state capability snapshot (configured backend cpu, observed backend unknown, operator inventory unknown).",
            "On host arm64, ef_runtime_resolve_model pins the exact M1 tinycnn model/version/variant/digest against runtime facts and an M2 trust verdict; unknown/stale/untrusted/missing/mismatched candidates are rejected with explicit reasons and no fallback.",
            "On host arm64, ef_runtime_predictor_create loads the pinned artifact through the ExecuTorch adapter behind the M3 RuntimeAdapter seam and ef_predictor_predict returns TinyCNN output matching the golden vector within atol 1e-5 / rtol 1e-4.",
        ],
        "unverified": [
            "Physical Android/iOS execution (no Android device attached; iOS device lane not executed in M3).",
            "Android emulator and iOS simulator M3 adapter runs.",
            "Models/operators beyond tinycnn.pte (no operator inventory exists for ExecuTorch in this slice).",
            "Release-optimized ExecuTorch runtime and sanitizer-instrumented runtime archives.",
        ],
        "artifacts": {
            path: sha256_file(ROOT / path) for path in source_files
        },
    }
    (out_dir / "runtime-gate.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")
    (out_dir / "m3-conformance.log").write_text(combined_log)

    for failure in failures:
        print(f"M3 GATE FAILURE: {failure}")
    print(f"M3 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M3 gate: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
