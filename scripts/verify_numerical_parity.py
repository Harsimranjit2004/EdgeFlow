#!/usr/bin/env python3
"""Compare little-endian Float32 reference and native inference artifacts."""

import argparse
import json
import math
import struct
import sys
from pathlib import Path

RELATIVE_EPSILON = 1e-12


def finite_nonnegative(value: str) -> float:
    try:
        parsed = float(value)
    except ValueError as error:
        raise argparse.ArgumentTypeError("must be a number") from error
    if not math.isfinite(parsed) or parsed < 0:
        raise argparse.ArgumentTypeError("must be finite and nonnegative")
    return parsed


def read_f32(path: Path, expected_count: int) -> list[float]:
    if not path.is_file():
        raise ValueError(f"file does not exist: {path}")
    raw = path.read_bytes()
    expected_size = expected_count * 4
    if len(raw) != expected_size:
        raise ValueError(
            f"{path}: expected exactly {expected_size} bytes for "
            f"{expected_count} Float32 values, got {len(raw)}"
        )
    values = list(struct.unpack(f"<{expected_count}f", raw))
    for index, value in enumerate(values):
        if not math.isfinite(value):
            raise ValueError(f"{path}: value {index} is not finite: {value}")
    return values


def compare(expected: list[float], actual: list[float], atol: float, rtol: float):
    rows = []
    abs_errors = []
    rel_errors = []
    mismatches = 0
    for index, (reference, observed) in enumerate(zip(expected, actual)):
        absolute = abs(observed - reference)
        relative = absolute / max(abs(reference), RELATIVE_EPSILON)
        passed = absolute <= atol + rtol * abs(reference)
        mismatches += not passed
        abs_errors.append(absolute)
        rel_errors.append(relative)
        rows.append({
            "index": index,
            "expected": reference,
            "actual": observed,
            "absolute_error": absolute,
            "relative_error": relative,
            "passed": bool(passed),
        })
    count = len(expected)
    return {
        "atol": atol,
        "rtol": rtol,
        "relative_error_epsilon": RELATIVE_EPSILON,
        "total_elements": count,
        "mismatched_elements": mismatches,
        "max_absolute_error": max(abs_errors, default=0.0),
        "mean_absolute_error": sum(abs_errors) / count if count else 0.0,
        "rmse": math.sqrt(sum(error * error for error in abs_errors) / count)
        if count else 0.0,
        "max_relative_error": max(rel_errors, default=0.0),
        "mean_relative_error": sum(rel_errors) / count if count else 0.0,
        "elements": rows,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--expected", required=True, type=Path)
    parser.add_argument("--actual", required=True, type=Path)
    parser.add_argument("--atol", type=finite_nonnegative, default=1e-5)
    parser.add_argument("--rtol", type=finite_nonnegative, default=1e-4)
    parser.add_argument("--elements", type=int, default=10)
    parser.add_argument("--json", type=Path, help="Optional machine-readable report")
    args = parser.parse_args()
    if args.elements <= 0:
        parser.error("--elements must be greater than zero")

    try:
        expected = read_f32(args.expected, args.elements)
        actual = read_f32(args.actual, args.elements)
    except (OSError, ValueError, struct.error) as error:
        print(f"Parity input error: {error}", file=sys.stderr)
        return 2

    report = compare(expected, actual, args.atol, args.rtol)
    print(
        "index expected actual absolute_error relative_error status"
    )
    for row in report["elements"]:
        print(
            f"{row['index']:5d} {row['expected']:.9g} {row['actual']:.9g} "
            f"{row['absolute_error']:.6g} {row['relative_error']:.6g} "
            f"{'PASS' if row['passed'] else 'FAIL'}"
        )
    print(json.dumps({key: value for key, value in report.items()
                      if key != "elements"}, indent=2, sort_keys=True))
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    return 0 if report["mismatched_elements"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
