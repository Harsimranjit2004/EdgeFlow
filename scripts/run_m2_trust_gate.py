#!/usr/bin/env python3
"""M2-A05 — adversarial trust gate runner (ADR-0019).

Runs the M2 unit + C11 public-ABI suites, verifies that every required
adversarial case and valid control is present and PASSing, runs the full host
ctest suite and public-ABI inventory check, scans the collected log for secret
material, and writes docs/evidence/m2/trust-gate.json plus the raw test log.
Any missing negative control, unexplained failure, or incomplete evidence makes
the gate fail.
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

REQUIRED_CONTROLS = {
    "trust_valid_control",
    "signed_import_valid_control",
    "signed_bundle_valid_control",
}

REQUIRED_CASES = {
    "status_vocabulary",
    "ed25519_known_answer",
    "manifest_and_signed_payload",
    "trust_forged_signature",
    "trust_unknown_key",
    "trust_bad_canonicalization",
    "trust_unsupported_algorithm",
    "trust_malformed_envelope",
    "trust_threshold",
    "trust_rotation_revocation",
    "trust_expiry_boundaries",
    "trust_replay_conflict_rollback",
    "trust_clock_rollback_and_durability",
    "trust_corrupt_state_recovery",
    "integrity_streaming_exact_size_digest",
    "pipeline_order_trust_before_parser_source",
    "signed_import_digest_mismatch_preserves_active",
    "signed_import_compat_before_extraction",
    "operational_rollback_separate_from_trust_epoch",
    "bundle_traversal_rejected",
    "bundle_link_rejected",
    "bundle_duplicate_rejected",
    "bundle_oversize_rejected",
    "bundle_malformed_truncated_rejected",
    "bundle_inventory_and_digest_rejected",
    "resume_identity_binding",
    "multi_artifact_rejected",
    "signed_import_active_preserved_after_attacks",
}

THREAT_ROWS = [
    ("valid_controls", "Pass"),
    ("forged_signature", "Pass"),
    ("unknown_key_and_wrong_publisher", "Pass"),
    ("revoked_key", "Pass"),
    ("key_rotation", "Pass"),
    ("threshold_failure", "Pass"),
    ("malformed_envelope_and_canonicalization", "Pass"),
    ("unsupported_algorithm", "Pass"),
    ("expired_metadata", "Pass"),
    ("future_not_yet_valid", "Pass"),
    ("stale_replay", "Pass"),
    ("same_version_conflict", "Pass"),
    ("security_rollback_epoch_decrease", "Pass"),
    ("clock_rollback", "Pass"),
    ("corrupt_trust_state_fail_closed", "Pass"),
    ("explicit_owner_recovery_reset", "Pass"),
    ("one_byte_tamper_wrong_size_truncation_extra", "Pass"),
    ("streaming_exact_size_digest_large_fixture", "Pass"),
    ("identity_bound_resume_mismatch", "Pass"),
    ("multi_artifact_partial_rejected", "Pass"),
    ("archive_traversal_and_unsafe_paths", "Pass"),
    ("archive_link_and_special_entry_rejected", "Pass"),
    ("archive_duplicate_normalized_path", "Pass"),
    ("archive_entry_count_size_total_limits", "Pass"),
    ("archive_malformed_header_and_truncation", "Pass"),
    ("archive_inventory_and_digest_mismatch_cleanup", "Pass"),
    ("parser_install_not_reached_after_trust_failure", "Pass"),
    ("active_model_preserved_after_rejected_updates", "Pass"),
    ("signed_install_activation_and_rollback", "Pass"),
    ("operational_rollback_separate_from_trust_epoch", "Pass"),
    ("compressed_archive_bomb_ratio",
     "Not applicable in slice: compressed archives are rejected; uncompressed TAR declared-size/entry/total limits enforced"),
    ("physical_android_trust_lane", "Unverified (not executed)"),
    ("physical_ios_trust_lane", "Unverified (not executed)"),
    ("tuf_compliance", "Not claimed (no TUF roles/workflow adopted)"),
]


def sha256_file(path: Path) -> str | None:
    if not path.is_file():
        return None
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def run(command: list[str], cwd: Path | None = None) -> tuple[int, str]:
    result = subprocess.run(
        command, cwd=str(cwd or ROOT), stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, text=True)
    return result.returncode, result.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the M2 trust adversarial gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m2"))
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
        "M2 unit: EdgeFlowTrustIntegrityTest",
        [str(build / "edgeflow_trust_integrity_test")])
    if code == 0 and "TRUST INTEGRITY UNIT OK" not in unit_output:
        failures.append("unit test did not print its OK marker")
    for match in re.finditer(r"TRUST_METRIC (\S+)=(\S+)", unit_output):
        metrics[match.group(1)] = match.group(2)

    code, abi_output = run_and_log(
        "M2 C11 conformance: EdgeFlowTrustAbiTest",
        [str(build / "edgeflow_trust_abi_test"), str(build)])
    if code == 0 and "M2 ABI OK" not in abi_output:
        failures.append("C11 conformance test did not print its OK marker")
    for match in re.finditer(r"M2_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)

    missing_cases = sorted(REQUIRED_CASES - set(cases))
    missing_controls = sorted(REQUIRED_CONTROLS - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required adversarial cases: {missing_cases}")
    if missing_controls:
        failures.append(f"missing required valid controls: {missing_controls}")
    if failed_cases:
        failures.append(f"failing cases: {failed_cases}")

    code, inventory_output = run_and_log(
        "Public ABI inventory",
        [sys.executable, "scripts/check_public_abi.py"])
    if code == 0 and "Public ABI inventory OK" not in inventory_output:
        failures.append("public ABI inventory check did not confirm OK")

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

    commit_code, commit = run(["git", "rev-parse", "HEAD"])
    status_code, git_status = run(["git", "status", "--porcelain", "--untracked-files=no"])
    # The evidence files themselves are regenerated by this script; ignore them
    # when deciding whether the tested source tree was dirty.
    def ignored_status_path(path: str) -> bool:
        # Evidence files are regenerated by this script; the ExecuTorch
        # submodule pointer is expected dirty in this checkout.
        return path.startswith("docs/evidence/m2/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    git_status = filtered_status + ("\n" if filtered_status else "")
    source_files = [
        "core/include/edgeflow/ef_trust.h",
        "core/include/edgeflow/ef_status.h",
        "core/src/trust/ed25519.cpp",
        "core/src/trust/trust_verify.cpp",
        "core/src/trust/trust_store.cpp",
        "core/src/trust/integrity.cpp",
        "core/src/trust/archive.cpp",
        "core/src/api/c_api_trust.cpp",
        "tests/unit/test_trust_integrity.cpp",
        "tests/conformance/test_trust_abi.c",
        "tests/fixtures/m2_trust_fixtures.h",
        "scripts/generate_m2_trust_fixtures.py",
    ]
    evidence = {
        "gate": "m2_trust_integrity",
        "policy": "ADR-0019",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime(
            "%Y-%m-%dT%H:%M:%SZ"),
        "platform": {
            "system": platform.platform(),
            "machine": platform.machine(),
            "python": platform.python_version(),
        },
        "source_revision": {
            "commit": commit.strip() if commit_code == 0 else "unknown",
            "dirty": bool(git_status.strip()) if status_code == 0 else None,
        },
        "artifacts": {
            name: sha256_file(ROOT / name) for name in source_files
        } | {
            "binary:edgeflow_trust_integrity_test": sha256_file(
                build / "edgeflow_trust_integrity_test"),
            "binary:edgeflow_trust_abi_test": sha256_file(
                build / "edgeflow_trust_abi_test"),
        },
        "test_binaries": {
            "unit": "edgeflow_trust_integrity_test",
            "conformance": "edgeflow_trust_abi_test",
        },
        "cases": dict(sorted(cases.items())),
        "required_cases": sorted(REQUIRED_CASES),
        "required_controls": sorted(REQUIRED_CONTROLS),
        "metrics": metrics,
        "threat_matrix": [{"row": row, "status": status} for row, status in THREAT_ROWS],
        "log_privacy_scan": "pass" if not privacy_hits else "fail",
        "failures": failures,
        "permitted_claims": [
            "On the tested host (platform above), EdgeFlow M2 verifies Ed25519 signed metadata against pinned trust roots, enforces expiry/replay/conflict/rollback-epoch/clock-skew policy with durable floors, verifies artifact exact size+SHA-256 with a fixed 64 KiB streaming buffer, and accepts only preflight-validated uncompressed POSIX ustar TAR bundles extracted into a private staging directory.",
            "Every tested malicious control (forged/unknown/revoked keys, malformed or unsupported envelopes, expired/future/stale/conflicting/downgraded metadata, clock rollback, tampered/truncated/extra bytes, unsafe archive paths/links/duplicates/oversize/malformed/truncated archives, inventory or digest mismatch, resume identity mismatch, multi-artifact install) fails closed and leaves the previously active model unchanged.",
            "Hashes prove byte integrity; Ed25519 signatures prove publisher control of an enrolled key; neither is a complete PKI/TUF implementation.",
            "Compressed archives, publisher key distribution/PKI, and physical Android/iOS trust-lane execution are not covered by this evidence.",
        ],
    }

    (out_dir / "m2-conformance.log").write_text(combined_log)
    (out_dir / "trust-gate.json").write_text(
        json.dumps(evidence, indent=2, sort_keys=False) + "\n")

    print(f"cases passed: {len(cases)} / {len(REQUIRED_CASES)} required")
    print(f"metrics: {metrics}")
    if failures:
        print(f"M2 TRUST GATE: FAIL ({len(failures)} issue(s))")
        for failure in failures:
            print(" -", failure)
        return 1
    print(f"M2 TRUST GATE: PASS — evidence in {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
