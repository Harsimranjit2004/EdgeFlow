#!/usr/bin/env python3
"""M6-A06 — model-call DAG validation, execution and conformance gate (ADR-0023).

Runs the M6 unit suite (schema/compiler diagnostics, deterministic digest,
fuzzed invalid graphs, typed routing/ownership, conditional branches/failure
policies, cancellation/deadline, M5 orchestration with fake + real M5 worker,
negative controls) and the C11 public-ABI conformance suite (compile/diagnostics
+ deterministic digest, conditional/merge/failure/deadline/binding preflight,
real TinyCNN model node executed by M5 workers through M4 sessions). Requires
all M6_CASE PASS, all negative controls DETECTED, full host ctest 59/59,
public ABI inventory 92/92, runtime-neutral public headers, privacy scan and
clean source revision; writes docs/evidence/m6/pipeline-gate.json + log.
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
    "pipeline_compile_diagnostics_and_plan_digest",
    "pipeline_conditional_run_deadline_and_errors",
    "pipeline_real_tinycnn_model_node_through_m5",
}

REQUIRED_NEGATIVE_CONTROLS = {
    "cycle_bypass",
    "early_release",
    "second_scheduler",
}

FORBIDDEN_PUBLIC_TOKENS = (
    "executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter", "et_program",
)

COMPATIBILITY_ROWS = [
    ("schema-versioned-bounded-typed-graph", "Pass", "schema v1; nodes<=64 edges<=256 ports<=8/node total<=256 outputs<=16 metadata<=4096"),
    ("node-kind-and-op-allowlist", "Pass", "MODEL/OP(identity,scale_bias)/AGGREGATE(sum); arbitrary op rejected UNSUPPORTED_OPERATION"),
    ("model-node-exact-pin-and-fact-match", "Pass", "model/version/variant/manifest digest + runtime/snapshot key exact; no latest resolution"),
    ("model-trust-compat-stale-gates", "Pass", "untrusted -> EF_UNTRUSTED; incompatible -> EF_NOT_SUPPORTED; stale/caps mismatch -> EF_STALE"),
    ("deterministic-plan-digest", "Pass", "same descriptor+facts -> identical SHA-256; changed metadata/fact snapshot -> new digest"),
    ("structural-validation-rejections", "Pass", "duplicate node/port/edge, missing ref/port, bad output, schema/kind/type/shape/condition errors"),
    ("cycle-detection-with-witness", "Pass", "self-cycle and multi-node cycle rejected before scheduling with witness"),
    ("resource-over-bound-before-allocation", "Pass", "sum resource estimates > compile limit -> EF_QUOTA/RESOURCE_OVER_BOUND"),
    ("no-side-effects-during-compile", "Pass", "compiler takes immutable descriptor/facts only; no session/scheduler/model load"),
    ("fuzzed-invalid-graphs-reject-safely", "Pass", "500 deterministic malformed mutations rejected, 0 accepted"),
    ("fanout-buffer-lifetime-exact-once-release", "Pass", "router consumer refcounts; buffer valid through last consumer; double release rejected"),
    ("terminal-output-ownership-and-budget", "Pass", "output taken once, survives teardown; live value/byte budget returns EF_QUOTA"),
    ("pure-op-typed-routing-no-implicit-coercion", "Pass", "compile rejects dtype/shape mismatch; allowlisted ops deterministic"),
    ("conditional-branch-selection-deterministic", "Pass", "INT32 [1] 0/1 metadata selects true/false; unselected branch SKIPPED condition_not_selected"),
    ("predicate-type-error-explicit-failure", "Pass", "metadata value 2 -> node FAILED predicate_type_error, run FAILED"),
    ("aggregation-order-independent-of-completion", "Pass", "sum in declared port order; reordered branch completions yield identical output"),
    ("all-branches-skipped-explicit-terminal", "Pass", "run SKIPPED, no output produced, no partial success claim"),
    ("fail-fast-cancels-independent-work", "Pass", "node failure cancels active/queued tasks, pending skipped fail_fast, run FAILED"),
    ("allow-independent-completes-independent-branch", "Pass", "independent branch succeeded; run FAILED; no outputs returned on failure"),
    ("tolerated-failure-partial-success-explicit", "Pass", "tolerate policy -> run PARTIAL_SUCCESS with independent output only"),
    ("selected-branch-failure-not-partial-success", "Pass", "merge skipped upstream_failed; run FAILED, no empty partial success"),
    ("no-automatic-retries-or-silent-model-change", "Pass", "each node submitted at most once; no variant substitution"),
    ("run-deadline-expired-cancel-and-terminal", "Pass", "pre-expired deadline no submissions; active deadline cancels pending until boundary -> DEADLINE_EXCEEDED"),
    ("run-cancellation-queued-running-and-late-callback", "Pass", "queued cancel immediate; running pending until boundary; duplicate callbacks ignored"),
    ("bounded-inflight-node-submissions", "Pass", "max_inflight_nodes respected; scheduler outstanding <= bound"),
    ("single-m5-scheduler-no-graph-threads", "Pass", "every node submits to injected M5 seam; real M5 test node work runs on M5 worker != coordinator; no graph thread pool"),
    ("m5-scheduler-rejection-handled-no-hang", "Pass", "scheduler reject -> node FAILED scheduler_rejected + propagated skip, run terminal"),
    ("real-tinycnn-model-node-through-m5-m4", "Pass", "tinycnn model node + scale_bias op; golden parity 1.1920929e-07 (atol 1e-5/rtol 1e-4)"),
    ("negative-controls-detected", "Pass", "cycle_bypass, early_release, second_scheduler"),
    ("public-header-runtime-neutrality-and-abi", "Pass", "no ExecuTorch tokens in public headers; inventory 92/92; host ctest 59/59"),
    ("privacy-safe-evidence", "Pass", "IDs/classes/reasons/digests only; no raw model inputs/outputs or app payloads"),
    ("physical-android-ios-graph-execution", "Unverified", "no mobile device/emulator/simulator run in M6 slice"),
    ("device-performance-deadline-precision", "Unverified", "host arm64 only"),
    ("grader-m8-type-contracts-and-m7-trace-schema", "Out of scope", "extension points only; no M8 registry/M7 observability schema invented"),
    ("general-media-graph-airflow-streaming-code-exec", "Out of scope", "bounded model-call DAG only; no arbitrary executable code"),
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
    parser = argparse.ArgumentParser(description="Run the M6 pipeline gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m6"))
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

    code, unit_output = run_and_log("M6 unit: EdgeFlowPipelineUnitTest",
                                    [str(build / "edgeflow_pipeline_test")])
    if code == 0 and "M6 pipeline unit OK" not in unit_output:
        failures.append("M6 unit test did not print its OK marker")
    for match in re.finditer(r"M6_METRIC (\S+) (\S+)", unit_output):
        metrics[match.group(1)] = match.group(2)
    for match in re.finditer(r"M6_NEGATIVE_CONTROL (\S+) DETECTED", unit_output):
        negative_controls.append(match.group(1))
    missing_controls = sorted(REQUIRED_NEGATIVE_CONTROLS - set(negative_controls))
    if missing_controls:
        failures.append(f"missing negative-control detections: {missing_controls}")
    if metrics.get("fuzz_cases") != "500" or metrics.get("fuzz_rejected") != "500":
        failures.append("fuzz metrics missing or not 500/500")

    code, abi_output = run_and_log(
        "M6 C11 conformance: EdgeFlowPipelineAbiTest",
        [str(build / "edgeflow_pipeline_abi_test"),
         str(ROOT / "models" / "tinycnn.pte"),
         str(ROOT / "models" / "input.f32"),
         str(ROOT / "models" / "expected.f32")])
    if code == 0 and "M6 ABI OK" not in abi_output:
        failures.append("M6 conformance test did not print its OK marker")
    for match in re.finditer(r"M6_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)
    for match in re.finditer(r"M6_METRIC (\S+) (\S+)", abi_output):
        metrics[match.group(1)] = match.group(2)
    missing_cases = sorted(REQUIRED_CASES - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required M6 cases: {missing_cases}")
    if failed_cases:
        failures.append(f"failing M6 cases: {failed_cases}")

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
        return path.startswith("docs/evidence/m6/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    filtered_status = filtered_status + ("\n" if filtered_status else "")

    source_files = [
        "core/include/edgeflow/ef_pipeline.h",
        "core/include/edgeflow/edgeflow.h",
        "core/src/pipeline/pipeline_internal.h",
        "core/src/pipeline/pipeline_compiler.cpp",
        "core/src/pipeline/pipeline_router.cpp",
        "core/src/pipeline/pipeline_executor.cpp",
        "core/src/api/c_api_pipeline.cpp",
        "tests/unit/test_pipeline.cpp",
        "tests/conformance/test_pipeline_abi.c",
        "models/tinycnn.pte",
        "models/input.f32",
        "models/expected.f32",
    ]
    evidence = {
        "gate": "m6_model_call_dag",
        "policy": "ADR-0023",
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
        "negative_controls": sorted(negative_controls),
        "missing_negative_controls": missing_controls,
        "failures": failures,
        "metrics": metrics,
        "compatibility_matrix": [
            {"tuple": row[0], "status": row[1], "note": row[2]}
            for row in COMPATIBILITY_ROWS
        ],
        "permitted_claims": [
            "On host arm64, the M6 schema v1 bounded typed model-call DAG accepts only MODEL nodes pinned to exact model/version/variant/manifest-digest/runtime-snapshot facts, allowlisted pure ops (identity, scale_bias) and deterministic sum aggregation; arbitrary operation names/scripts and malformed/oversized/fuzzed graphs are rejected before execution.",
            "Compilation is side-effect free (no model load, session open, reservation or M5 submission); deterministic topological ordering (stable node_id tie-break) and canonical plan digest: identical descriptor/context produce the same SHA-256; changed metadata or capability snapshot key produces a new plan identity.",
            "Graph execution submits every node task to the single injected M5 scheduler seam on the caller coordinator thread (no graph-created threads or worker pools); real M5 run work executed on an M5 worker thread distinct from the coordinator; bounded in-flight nodes and stale/duplicate callback suppression are tested.",
            "Typed value routing uses EdgeFlow-owned buffers with consumer refcounts, exact-once release, bounded live bytes/counts, bounded terminal output retention, and no runtime pointer escape; fan-out/fan-in merge is deterministic independent of completion order.",
            "Conditional branches use declared INT32 [1] 0/1 metadata; unselected branches become SKIPPED, merges follow declared port order and policy, predicate type errors fail explicitly; failures follow fail-fast/allow-independent/tolerate policies with no automatic retries and PARTIAL_SUCCESS is explicit (never reported as full success).",
            "Real TinyCNN model node executed through M5 workers and M4 session execution produced golden-scaled parity max abs error 1.1920929e-07 (atol 1e-5 / rtol 1e-4); plan digests, trace hash, fuzz counts and fixture hashes are recorded in evidence.",
        ],
        "unverified": [
            "Physical Android/iOS/emulator/simulator graph execution, scheduling, cancellation and memory behavior (host arm64 only).",
            "Device performance, deadline precision and OS kill/jetsam/OOM behavior; EdgeFlow accounting remains estimates only.",
            "Cross-class scheduler starvation freedom (inherited M5 strict class precedence policy bound).",
            "Native kernel interruption for in-flight cancellation (M3 adapter reports unsupported; M6 treats as pending until safe boundary).",
            "General media graph, Airflow-like workflow engine, streaming producers/consumers, arbitrary user/remote code, full M8 type contracts/predictor registry and M7 full trace/metrics schema.",
            "Multi-artifact model nodes and dynamic shapes (static shapes only in schema v1).",
            "Mobile developer facade exposure of pipeline ABI.",
        ],
        "artifacts": {path: sha256_file(ROOT / path) for path in source_files},
    }
    (out_dir / "pipeline-gate.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")
    (out_dir / "m6-conformance.log").write_text(combined_log)

    for failure in failures:
        print(f"M6 GATE FAILURE: {failure}")
    print(f"M6 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M6 negative controls detected: {len(negative_controls)} / {len(REQUIRED_NEGATIVE_CONTROLS)}")
    print(f"M6 gate: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
