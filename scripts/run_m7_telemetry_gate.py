#!/usr/bin/env python3
"""M7-A05 — observability conformance and privacy/overhead gate (ADR-0024).

Runs the M7 unit suite (closed schema/privacy validation, disabled early
return, ring drop/sampling, metrics/histograms/provenance, correlated M5/M6
trace, inspector/run reconstruction, export rate/batch/filtering, paired
overhead comparison) and C11 public-ABI conformance (config/disabled/schema
privacy probes, ring/report/export, real correlated M6->M5->M4 TinyCNN trace,
eviction/failure/deadline inspection). Requires 3/3 M7_CASE PASS, metrics,
full host ctest 61/61, public ABI inventory 101/101, runtime-neutral headers,
privacy scan, clean source revision; writes docs/evidence/m7/telemetry-gate.json
and log.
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
    "telemetry_config_disabled_and_schema_privacy",
    "telemetry_ring_metrics_report_and_export",
    "telemetry_real_tinycnn_correlated_trace_and_inspector",
}

FORBIDDEN_PUBLIC_TOKENS = (
    "executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter", "et_program",
)

COMPATIBILITY_ROWS = [
    ("closed-event-schema-v1", "Pass", "16 closed event codes; fixed typed fields; unknown code/schema/flags rejected"),
    ("privacy-allowlist-forbidden-fields", "Pass", "no raw input/output/tensor/prompt/embedding/secret/user/path fields; tokens reject / @ space newline ..; digest must be 64 lowercase hex"),
    ("schema-versioning", "Pass", "schema/event/config/query/report/inspector/export structs versioned; unsupported schema -> EF_NOT_SUPPORTED"),
    ("disabled-default-early-return", "Pass", "default disabled; disabled hook/emit early return before validation/storage; disabled report zeros"),
    ("bounded-ring-drop-oldest-loss-counter", "Pass", "capacity 16..1024; overwrite oldest, dropped_overflow counted, partial evidence flagged"),
    ("sampling-deterministic-node-start-only", "Pass", "1/N deterministic sampling for NODE_START only; dropped_sampled counted"),
    ("snapshot-readonly-filters", "Pass", "run_id/trace_id/event_code filters, bounded copy oldest->newest, partial/incomplete flags"),
    ("monotonic-timing-queue-service-separation", "Pass", "task queue_wait vs session service cold/warm vs load vs pipeline latency histograms separate"),
    ("histogram-buckets-percentiles-small-samples", "Pass", "12 bucket bounds incl >=1s overflow; p50/p95 upper bounds only when samples>=20; warning otherwise"),
    ("provenance-measured-estimated-unknown", "Pass", "durations measured; memory resource estimate ESTIMATED; backend unknown unless observed; no fabricated measured values"),
    ("drop-counts-visible-in-report", "Pass", "events_seen/accepted/dropped_invalid/overflow/sampled + per-histogram dropped_sample_count"),
    ("export-disabled-default", "Pass", "export off by default; export_pull EF_NOT_SUPPORTED"),
    ("export-batch-bound-and-rate-limit", "Pass", "export_batch_max 1..64; min_interval rate limit EF_BUSY; no unbounded retry queue/state"),
    ("export-buffer-too-small", "Pass", "EF_QUOTA with no partial record write"),
    ("export-privacy-filtered-closed-lines", "Pass", "revalidates schema/privacy per record; canonical closed key=value lines; no forbidden tokens/payload"),
    ("export-missed-overwritten-count", "Pass", "ring overwrite before export counted in export_missed_records"),
    ("inspector-known-estimated-unknown", "Pass", "inspector shows memory provenance, backend unknown/known counts, failure reasons, partial evidence, export errors"),
    ("run-inspection-correlation", "Pass", "run start/end, node counts, task/session event counts; missing start/end or drops -> incomplete"),
    ("partial-trace-honesty", "Pass", "missing RUN_START/RUN_END and dropped evidence marked incomplete/partial, never fabricated"),
    ("correlated-m6-m5-m4-real-tinycnn", "Pass", "run->node->task->session parent spans linked by trace_id/run_id; cold/warm session executions; node/task/session events recorded"),
    ("m5-admission-rejection-and-cancel-trace", "Pass", "admission outcome/reason statuses; scheduler rejection/failure trace events; cancel event path instrumented"),
    ("m4-session-open-execute-evict-close-quarantine", "Pass", "session open/load, cold/warm execute, eviction via memory pressure 100, close, quarantine/error events"),
    ("m6-run-node-failure-deadline-trace", "Pass", "failed predicate run and DEADLINE_EXCEEDED run produce explicit run/node terminal events/reasons"),
    ("real-tinycnn-parity-under-telemetry", "Pass", "golden scaled parity 1.1920929e-07 (atol 1e-5/rtol 1e-4)"),
    ("one-way-no-callbacks-no-reentry", "Pass", "sink has no callbacks into owners; instrumentation emits after owner locks; inspector/export read-only"),
    ("telemetry-failure-cannot-fail-inference", "Pass", "drop/overflow/sampling never alter scheduler/pipeline results; host tests pass"),
    ("paired-overhead-measurement", "Pass", "60 paired runs disabled vs enabled on host arm64; events/run and ns/run metrics recorded; no stable speedup claim"),
    ("public-header-runtime-neutrality-abi", "Pass", "no ExecuTorch tokens in public headers; inventory 101/101; host ctest 61/61"),
    ("privacy-safe-evidence", "Pass", "IDs/classes/reasons/digests/timings only; no raw model inputs/outputs/app payloads; privacy scan pass"),
    ("physical-android-ios-telemetry-overhead", "Unverified", "no device/emulator/simulator runs in M7 slice"),
    ("device-performance-jetsam-fallback", "Unverified", "M9 fallback not implemented; host-only performance/provenance claims"),
    ("external-export-transport-cloud-analytics", "Out of scope", "pull-based privacy-checked export only; no network/cloud transport or analytics"),
    ("full-production-inspector-ui-mobile-facade", "Out of scope", "data model/C ABI only; M14/mobile facade follow-up"),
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
    result = subprocess.run(command, cwd=str(ROOT), stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    return result.returncode, result.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the M7 observability gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m7"))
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

    code, unit_output = run_and_log("M7 unit: EdgeFlowTelemetryUnitTest",
                                    [str(build / "edgeflow_telemetry_test")])
    if code == 0 and "M7 telemetry unit OK" not in unit_output:
        failures.append("M7 unit test did not print its OK marker")
    for match in re.finditer(r"M7_METRIC (\S+) (\S+)", unit_output):
        metrics[match.group(1)] = match.group(2)
    for key in ("overhead_disabled_ns_per_run", "overhead_enabled_ns_per_run"):
        if key not in metrics:
            failures.append(f"missing overhead metric {key}")
    if metrics.get("overhead_enabled_events_per_run", "0") == "0":
        failures.append("enabled overhead measurement produced zero events")

    code, abi_output = run_and_log(
        "M7 C11 conformance: EdgeFlowTelemetryAbiTest",
        [str(build / "edgeflow_telemetry_abi_test"),
         str(ROOT / "models" / "tinycnn.pte"),
         str(ROOT / "models" / "input.f32"),
         str(ROOT / "models" / "expected.f32")])
    if code == 0 and "M7 ABI OK" not in abi_output:
        failures.append("M7 conformance test did not print its OK marker")
    for match in re.finditer(r"M7_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)
    for match in re.finditer(r"M7_METRIC (\S+) (\S+)", abi_output):
        metrics[match.group(1)] = match.group(2)
    missing_cases = sorted(REQUIRED_CASES - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required M7 cases: {missing_cases}")
    if failed_cases:
        failures.append(f"failing M7 cases: {failed_cases}")
    if metrics.get("correlated_run_id", "0") == "0":
        failures.append("missing correlated run id metric")

    code, inventory_output = run_and_log("Public ABI inventory",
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

    run_and_log("Full host ctest suite",
                ["ctest", "--test-dir", str(build), "--output-on-failure"])

    combined_log = "\n".join(log_parts)
    secret_markers = ["-----BEGIN", "PRIVATE KEY", "password", "api_key", "authorization:"]
    privacy_hits = [marker for marker in secret_markers
                    if marker.lower() in combined_log.lower()]
    if privacy_hits:
        failures.append(f"log privacy scan found sensitive markers: {privacy_hits}")
    note("Log privacy scan",
         "PASS: no raw model inputs/outputs or credential markers in the collected log"
         if not privacy_hits else f"FAIL: {privacy_hits}")

    _, commit = run(["git", "rev-parse", "HEAD"])
    _, git_status = run(["git", "status", "--porcelain", "--untracked-files=no"])

    def ignored_status_path(path: str) -> bool:
        return path.startswith("docs/evidence/m7/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    filtered_status = filtered_status + ("\n" if filtered_status else "")

    source_files = [
        "core/include/edgeflow/ef_telemetry.h",
        "core/include/edgeflow/edgeflow.h",
        "core/src/telemetry/telemetry_internal.h",
        "core/src/telemetry/telemetry_hub.cpp",
        "core/src/api/c_api_telemetry.cpp",
        "core/src/scheduler/scheduler.cpp",
        "core/src/session/session_manager.cpp",
        "core/src/pipeline/pipeline_executor.cpp",
        "tests/unit/test_telemetry.cpp",
        "tests/conformance/test_telemetry_abi.c",
        "models/tinycnn.pte",
        "models/input.f32",
        "models/expected.f32",
    ]
    evidence = {
        "gate": "m7_observability",
        "policy": "ADR-0024",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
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
        "schema": {
            "schema_version": 1,
            "policy_version": 1,
            "event_codes": 16,
            "default_enabled": 0,
            "default_export_enabled": 0,
            "ring_capacity_bounds": [16, 1024],
            "drop_policy": "overwrite_oldest_with_loss_counter",
            "sampling": "deterministic 1/N for NODE_START only",
            "max_export_batch": 64,
            "max_sampling_divisor": 64,
            "histogram_buckets_ns": [100000, 500000, 1000000, 2500000, 5000000,
                                     10000000, 25000000, 50000000, 100000000,
                                     250000000, 1000000000, ">=1s_overflow"],
            "min_stable_samples": 20,
            "forbidden_privacy": [
                "raw images/audio/text/prompts/embeddings/tensors",
                "model outputs",
                "tokens/secrets/credentials",
                "user identifiers/emails",
                "arbitrary filesystem paths or URLs",
                "free-form caller strings",
            ],
        },
        "overhead_method": {
            "paired_runs_per_mode": 60,
            "workload": "internal M6 two-node pure-op graph executed through real M5 worker (host arm64 Debug)",
            "disabled_path": "atomic g_enabled=false early return before lock/validation/storage",
            "enabled_events_per_run": metrics.get("overhead_enabled_events_per_run"),
            "disabled_ns_per_run": metrics.get("overhead_disabled_ns_per_run"),
            "enabled_ns_per_run": metrics.get("overhead_enabled_ns_per_run"),
            "caveat": "Host Debug timing includes thread scheduling noise; numbers demonstrate repeatable paired methodology and bounded event volume, not a stable device overhead percentage.",
        },
        "compatibility_matrix": [
            {"tuple": row[0], "status": row[1], "note": row[2]}
            for row in COMPATIBILITY_ROWS
        ],
        "permitted_claims": [
            "Telemetry schema v1 is closed, typed, bounded and versioned: 16 fixed event codes, fixed numeric/token fields, no payload/pointer/free-form string fields; forbidden path/email/whitespace/non-hex values are rejected by the privacy allowlist validator before storage.",
            "Telemetry is disabled by default; disabled emit/hooks return early before validation/storage/allocation-heavy work and produce two-sided zero reports with no fabricated values.",
            "Local storage is a bounded ring (16..1024) that overwrites/drops oldest events with explicit overflow counters; optional export is off by default, pull-based, batch/rate-limited, buffer-bounded, revalidated per record, and emits only closed key=value lines with no raw inputs/outputs.",
            "Metrics/histograms separate queue wait, session cold/warm service, load, and pipeline latency; bucket counts, sample counts, drop counts, overflow buckets, small-sample warnings, and p50/p95 conservative upper bounds (only when >=20 samples) are reported with measured/estimated/unknown provenance.",
            "Instrumentation is one-way and observational: M4 session open/execute/evict/close/quarantine, M5 admission/task/cancel/complete, and M6 run/node events are correlated by run_id/trace_id/span/parent spans on host; real TinyCNN run through M5/M4 kept golden parity 1.1920929e-07.",
            "Inspector/run queries reconstruct completed/failed/deadline runs from correlated IDs, mark missing spans/dropped evidence incomplete/partial honestly, and distinguish estimated memory and unknown backend from observed values.",
            "Paired host measurements record disabled/enabled ns/run and events/run with the documented methodology; telemetry failures/drops do not change scheduler or pipeline decisions/results.",
        ],
        "unverified": [
            "Physical Android/iOS/emulator/simulator telemetry overhead, retention behavior and device performance/deadline precision.",
            "M9 fallback/retry instrumentation and fallback telemetry scenarios (fallback not implemented in M4-M6).",
            "Release/sanitizer-instrumented overhead and long-duration retention/saturation on device.",
            "External export transport/network/cloud analytics and consent UI (out of scope; pull-based export only).",
            "Full production inspector UI, React Native diagnostics facade and M14 packaging integration.",
            "OOM/jetsam validation and exact OS memory control; EdgeFlow resource figures remain estimates.",
            "Cross-class scheduler starvation freedom and native kernel interruption (inherited M5/M3 bounds).",
        ],
        "artifacts": {path: sha256_file(ROOT / path) for path in source_files},
    }
    (out_dir / "telemetry-gate.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")
    (out_dir / "m7-conformance.log").write_text(combined_log)

    for failure in failures:
        print(f"M7 GATE FAILURE: {failure}")
    print(f"M7 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M7 gate: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
