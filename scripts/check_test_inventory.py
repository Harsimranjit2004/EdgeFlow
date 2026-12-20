#!/usr/bin/env python3
"""W6-A03 — a quality gate fails when a required CTest test is not discovered.

Reads the actual test inventory with `ctest --test-dir <dir> -N` and compares it
with a required list; a missing test is a gate failure, not a silent skip.
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

TEST_LINE = re.compile(r"Test\s+#\d+:\s+(\S+)")


def discovered_tests(build_dir: Path) -> list[str]:
    result = subprocess.run(
        ["ctest", "--test-dir", str(build_dir), "-N"],
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(f"ctest -N failed in {build_dir}: {result.stderr.strip()}")
    return TEST_LINE.findall(result.stdout)


def load_expected(path: Path) -> list[str]:
    names: list[str] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        names.append(line)
    return names


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Compare CTest discovery with a required list")
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--expected", required=True)
    parser.add_argument("--output", help="write the discovered test names to this file")
    args = parser.parse_args(argv)

    try:
        discovered = discovered_tests(Path(args.build_dir))
    except RuntimeError as error:
        print(f"test inventory FAILED: {error}", file=sys.stderr)
        return 2

    if args.output:
        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text("\n".join(discovered) + "\n", encoding="utf-8")

    expected = load_expected(Path(args.expected))
    missing = [name for name in expected if name not in discovered]
    extra = [name for name in discovered if name not in expected]
    print(
        f"test inventory: {len(discovered)} discovered, {len(expected)} required, "
        f"{len(missing)} missing, {len(extra)} extra"
    )
    if missing:
        print("missing required tests:", file=sys.stderr)
        for name in missing:
            print(f"  - {name}", file=sys.stderr)
        return 1
    print(f"Test inventory OK: {len(expected)} required tests discovered")
    if extra:
        print(f"note: {len(extra)} extra test(s) not in the required list: {', '.join(extra)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
