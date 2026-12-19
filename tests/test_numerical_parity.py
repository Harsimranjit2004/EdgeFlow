#!/usr/bin/env python3
import math
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PARITY = ROOT / "scripts" / "verify_numerical_parity.py"


def write_floats(path: Path, values):
    path.write_bytes(struct.pack(f"<{len(values)}f", *values))


class NumericalParityTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.expected = self.directory / "expected.f32"
        self.actual = self.directory / "actual.f32"

    def run_checker(self, *extra):
        return subprocess.run(
            [sys.executable, str(PARITY), "--expected", str(self.expected),
             "--actual", str(self.actual), "--elements", "2", *extra],
            capture_output=True, text=True, check=False)

    def test_identical_values_pass(self):
        write_floats(self.expected, [0.0, 1.25])
        write_floats(self.actual, [0.0, 1.25])
        self.assertEqual(self.run_checker().returncode, 0)

    def test_difference_within_tolerance_passes(self):
        write_floats(self.expected, [1.0, 2.0])
        write_floats(self.actual, [1.00005, 2.0001])
        self.assertEqual(self.run_checker().returncode, 0)

    def test_difference_outside_tolerance_fails(self):
        write_floats(self.expected, [1.0, 2.0])
        write_floats(self.actual, [1.01, 2.0])
        self.assertEqual(self.run_checker().returncode, 1)

    def test_near_zero_uses_absolute_tolerance(self):
        write_floats(self.expected, [0.0, 1e-20])
        write_floats(self.actual, [5e-6, 1e-20])
        self.assertEqual(self.run_checker().returncode, 0)

    def test_missing_output_fails(self):
        write_floats(self.expected, [0.0, 1.0])
        self.assertEqual(self.run_checker().returncode, 2)

    def test_incorrect_size_fails(self):
        write_floats(self.expected, [0.0, 1.0])
        self.actual.write_bytes(struct.pack("<f", 1.0))
        self.assertEqual(self.run_checker().returncode, 2)

    def test_nan_and_infinity_are_rejected(self):
        for value in (math.nan, math.inf, -math.inf):
            with self.subTest(value=value):
                write_floats(self.expected, [0.0, 1.0])
                write_floats(self.actual, [value, 1.0])
                self.assertEqual(self.run_checker().returncode, 2)

    def test_invalid_tolerances_fail(self):
        write_floats(self.expected, [0.0, 1.0])
        write_floats(self.actual, [0.0, 1.0])
        for value in ("-1", "nan", "inf"):
            with self.subTest(value=value):
                self.assertNotEqual(
                    self.run_checker("--atol", value).returncode, 0)

    def test_report_contains_metrics_and_element_rows(self):
        write_floats(self.expected, [1.0, 2.0])
        write_floats(self.actual, [1.0, 2.0])
        report = self.directory / "report.json"
        result = self.run_checker("--json", str(report))
        self.assertEqual(result.returncode, 0)
        text = report.read_text()
        self.assertIn('"rmse": 0.0', text)
        self.assertIn('"elements"', text)


if __name__ == "__main__":
    unittest.main(verbosity=2)
