#!/usr/bin/env python3
"""Run invalid EValue/index tests in isolation from the successful runner path."""

import argparse
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", required=True, type=Path)
    parser.add_argument("--model", required=True, type=Path)
    parser.add_argument("--input", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="edgeflow-invalid-input-") as temp:
        output = Path(temp) / "must-not-exist.f32"
        result = subprocess.run(
            [str(args.runner), str(args.model), str(args.input), str(output),
             "--negative-input-tests"],
            capture_output=True, text=True, check=False)
        if result.returncode != 0:
            print(result.stdout)
            print(result.stderr)
            return result.returncode or 1
        if output.exists():
            print("Negative-input test unexpectedly wrote an inference output")
            return 1
        if "Wrong type and invalid input index rejected" not in result.stdout:
            print("Negative-input checks were not reported as executed")
            print(result.stdout)
            return 1
    print("Negative input binding tests passed; no output artifact was created")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
