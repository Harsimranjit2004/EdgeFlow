#!/usr/bin/env python3
"""Run the native runner on all deterministic inputs and check parity."""

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", required=True, type=Path)
    parser.add_argument("--model", required=True, type=Path)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--checker", required=True, type=Path)
    args = parser.parse_args()
    manifest = json.loads(args.manifest.read_text())
    fixture_dir = args.manifest.parent
    failures = 0

    for name, fixture in manifest["fixtures"].items():
        expected = fixture_dir / fixture["expected"]
        input_path = fixture_dir / fixture["input"]
        second_fixture = manifest["fixtures"]["second"]
        second_expected = fixture_dir / second_fixture["expected"]
        second_input = fixture_dir / second_fixture["input"]
        with tempfile.TemporaryDirectory(prefix=f"edgeflow-{name}-") as temp:
            output = Path(temp) / "actual.f32"
            repeated_output = Path(temp) / "repeated.f32"
            if output.exists() or repeated_output.exists():
                raise RuntimeError("isolated output unexpectedly exists")
            run = subprocess.run(
                [str(args.runner), str(args.model), str(input_path), str(output),
                 "--repeat-input", str(second_input), "--repeat-output",
                 str(repeated_output)],
                capture_output=True, text=True, check=False)
            if run.returncode != 0:
                print(f"FAIL {name}: native runner exit {run.returncode}")
                print(run.stdout)
                print(run.stderr, file=sys.stderr)
                failures += 1
                continue
            if not output.is_file() or not repeated_output.is_file():
                print(f"FAIL {name}: runner did not create both output files")
                failures += 1
                continue
            check = subprocess.run(
                [sys.executable, str(args.checker), "--expected", str(expected),
                 "--actual", str(output), "--elements", "10", "--atol", "1e-5",
                 "--rtol", "1e-4"],
                capture_output=True, text=True, check=False)
            second_check = subprocess.run(
                [sys.executable, str(args.checker), "--expected", str(second_expected),
                 "--actual", str(repeated_output), "--elements", "10", "--atol", "1e-5",
                 "--rtol", "1e-4"],
                capture_output=True, text=True, check=False)
            if check.returncode != 0 or second_check.returncode != 0:
                print(f"FAIL {name}: primary={check.returncode}, repeated={second_check.returncode}")
                print(check.stdout)
                print(second_check.stdout)
                print(check.stderr, second_check.stderr, file=sys.stderr)
                failures += 1
            else:
                print(f"PASS {name}: primary and distinct rebound outputs match references")

    print(f"Native parity: {len(manifest['fixtures']) - failures} passed, {failures} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
