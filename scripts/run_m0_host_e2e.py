#!/usr/bin/env python3
"""W8-A02 — produce the M0 host end-to-end evidence packet.

Runs the public-ABI C11 gate client (real TinyCNN through the real ExecuTorch
adapter) plus the private handle-registry counters test, and freezes the result
together with source/toolchain/fixture hashes into
docs/evidence/w8/host-e2e-evidence.json.

usage: run_m0_host_e2e.py [--build-dir build] [--out docs/evidence/w8/host-e2e-evidence.json] [--cycles 100]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import platform
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FIXTURES = [
    "models/tinycnn.pte",
    "models/input.f32",
    "models/expected.f32",
    "models/fixture.json",
]


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def run(command: list[str], cwd: Path | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(command, cwd=cwd, capture_output=True, text=True)


def git_revision() -> dict[str, object]:
    revision = run(["git", "rev-parse", "HEAD"], cwd=ROOT)
    status = run(["git", "status", "--porcelain"], cwd=ROOT)
    return {
        "commit": revision.stdout.strip() if revision.returncode == 0 else "unknown",
        "dirty_paths": [line for line in status.stdout.splitlines() if line.strip()],
    }


def parse_metrics(output: str) -> dict[str, object]:
    metrics: dict[str, object] = {}
    for line in output.splitlines():
        if not line.startswith("METRIC "):
            continue
        key, _, value = line[len("METRIC "):].partition("=")
        try:
            metrics[key] = int(value)
        except ValueError:
            try:
                metrics[key] = float(value)
            except ValueError:
                metrics[key] = value
    return metrics


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the M0 host end-to-end gate and freeze evidence")
    parser.add_argument("--build-dir", default="build")
    parser.add_argument("--out", default="docs/evidence/w8/host-e2e-evidence.json")
    parser.add_argument("--cycles", type=int, default=100)
    args = parser.parse_args()

    build_dir = (ROOT / args.build_dir).resolve()
    e2e_bin = build_dir / "edgeflow_m0_e2e_client_test"
    counters_bin = build_dir / "edgeflow_m0_lifecycle_counters_test"
    for binary in (e2e_bin, counters_bin):
        if not binary.exists():
            print(f"missing binary {binary}; build the target first", file=sys.stderr)
            return 1

    corrupt_path = build_dir / "edgeflow_w8_corrupt_model.pte"
    e2e = run([
        str(e2e_bin),
        str(ROOT / "models/tinycnn.pte"),
        str(ROOT / "models/input.f32"),
        str(ROOT / "models/expected.f32"),
        str(corrupt_path),
        str(args.cycles),
    ], cwd=ROOT)
    if e2e.returncode != 0 or "M0 HOST E2E OK" not in e2e.stdout:
        print(e2e.stdout, file=sys.stderr)
        print(e2e.stderr, file=sys.stderr)
        print("host end-to-end gate client failed", file=sys.stderr)
        return 1

    counters = run([
        str(counters_bin),
        str(ROOT / "models/tinycnn.pte"),
        str(ROOT / "models/expected.f32"),
        str(ROOT / "models/input.f32"),
    ], cwd=ROOT)
    if counters.returncode != 0 or "M0 lifecycle counters OK" not in counters.stdout:
        print(counters.stdout, file=sys.stderr)
        print(counters.stderr, file=sys.stderr)
        print("lifecycle counters test failed", file=sys.stderr)
        return 1

    executorch_commit = (ROOT / "docs/evidence/m0-executorch-commit.txt").read_text(encoding="utf-8").strip()
    manifest = {
        "schema": "edgeflow-m0-host-e2e-v1",
        "generated_at_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "revision": git_revision(),
        "api": {
            "abi": "v1",
            "exported_functions": 21,
            "inventory": "docs/mobile/abi-inventory.txt",
        },
        "runtime": {
            "adapter": "core/src/adapter/executorch (W3, ADR-0005)",
            "executorch_commit": executorch_commit,
            "eval_mode": "portable kernels, host arm64 (no accelerator)",
            "backend_reported": "unknown",
        },
        "model": {
            "path": "models/tinycnn.pte",
            "sha256": sha256(ROOT / "models/tinycnn.pte"),
            "input_sha256": sha256(ROOT / "models/input.f32"),
            "expected_sha256": sha256(ROOT / "models/expected.f32"),
            "fixture_json_sha256": sha256(ROOT / "models/fixture.json"),
        },
        "environment": {
            "platform": platform.platform(),
            "machine": platform.machine(),
            "python": platform.python_version(),
            "xcode_swift": run(["swift", "--version"]).stdout.splitlines()[0] if run(["swift", "--version"]).stdout else "unknown",
            "cmake": run(["cmake", "--version"]).stdout.splitlines()[0] if run(["cmake", "--version"]).stdout else "unknown",
            "host_identity": "docs/ci/host-ci.md (scripts/host_identity.sh)",
        },
        "host_e2e": {
            "command": f"{args.build_dir}/edgeflow_m0_e2e_client_test models/tinycnn.pte models/input.f32 "
                       f"models/expected.f32 <build>/edgeflow_w8_corrupt_model.pte {args.cycles}",
            "result": "M0 HOST E2E OK",
            "metrics": parse_metrics(e2e.stdout),
            "checks": [
                "engine create through public C ABI",
                "predictor create for real model path",
                "input spec [1,3,32,32] float32 and output spec [1,10] float32",
                "cold predict matches golden within atol=1e-5 rtol=1e-4",
                "warm predicts match golden",
                "asynchronous submit/wait/result matches golden",
                "malformed input (wrong data_size, wrong rank) -> EF_INVALID_ARGUMENT, no output published",
                "missing model -> EF_NOT_FOUND, no predictor published",
                "corrupt model -> non-OK status with message, no predictor published",
                f"{args.cycles} repeated create/load/invoke/release/close cycles, all outputs within tolerance",
            ],
        },
        "lifecycle_counters": {
            "command": f"{args.build_dir}/edgeflow_m0_lifecycle_counters_test models/tinycnn.pte models/expected.f32 models/input.f32",
            "result": counters.stdout.strip(),
            "active_handles_after_each_cycle": "engine/predictor/buffer/run equal to baseline",
        },
        "limitations": [
            "metrics are single-process wall-clock numbers on this host; warm mean includes allocator/runtime variance",
            "runtime backend is unknown: the adapter does not expose observed accelerator usage",
            "physical Android/iOS device evidence and mobile real-model execution are not covered by this packet",
        ],
    }

    out_path = (ROOT / args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(manifest, indent=2, sort_keys=False) + "\n", encoding="utf-8")
    print(f"wrote {out_path.relative_to(ROOT)}")
    metrics = manifest["host_e2e"]["metrics"]
    print("host e2e:", manifest["host_e2e"]["result"],
          f"max_abs_error={metrics.get('max_abs_error')}",
          f"cold_model_load_ms={metrics.get('cold_model_load_ms')}",
          f"cold_inference_ms={metrics.get('cold_inference_ms')}",
          f"warm_inference_ms_mean={metrics.get('warm_inference_ms_mean')}",
          f"cycles={metrics.get('lifecycle_cycles_completed')}")
    print("lifecycle:", manifest["lifecycle_counters"]["result"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
