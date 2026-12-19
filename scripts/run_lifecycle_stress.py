#!/usr/bin/env python3
"""Repeat full runner model/Program/Method initialization and process teardown."""

import argparse
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runner", required=True, type=Path)
    parser.add_argument("--model", required=True, type=Path)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--iterations", type=int, default=1000)
    args = parser.parse_args()
    if args.iterations <= 0:
        parser.error("--iterations must be positive")

    for index in range(args.iterations):
        with tempfile.TemporaryDirectory(prefix=f"edgeflow-lifecycle-{index}-") as temp:
            output = Path(temp) / "should-not-be-created.f32"
            result = subprocess.run(
                [str(args.runner), str(args.model), str(args.input), str(output),
                 "--lifecycle-only"],
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                text=True, check=False)
            if result.returncode != 0 or output.exists():
                print(f"FAIL lifecycle iteration {index}: exit={result.returncode}")
                if result.stderr:
                    print(result.stderr)
                return 1
        if (index + 1) % 100 == 0 or index + 1 == args.iterations:
            print(f"Completed {index + 1}/{args.iterations} lifecycle cycles")
    print("Lifecycle stress passed. Each cycle used a fresh process; this checks "
          "cleanup on process teardown, not same-process leak accumulation.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
