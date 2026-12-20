#!/usr/bin/env python3
"""W6-A02 - unit tests for scripts/verify_fixtures.py (synthetic fixtures only)."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "verify_fixtures.py"


def load_module():
    spec = importlib.util.spec_from_file_location("verify_fixtures", SCRIPT)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load {SCRIPT}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


VF = load_module()


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


class FixtureVerificationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.models = Path(self.temp.name)
        self.model_bytes = b"fake-model-bytes" * 4
        (self.models / "tinycnn.pte").write_bytes(self.model_bytes)
        self.input_bytes = b"\x00" * (1 * 3 * 32 * 32 * 4)
        self.expected_bytes = b"\x00" * (1 * 10 * 4)
        (self.models / "input.f32").write_bytes(self.input_bytes)
        (self.models / "expected.f32").write_bytes(self.expected_bytes)

        self.fixture_manifest = {
            "input_shape": [1, 3, 32, 32],
            "output_shape": [1, 10],
            "dtype": "float32",
            "byte_order": "little",
            "method": "forward",
            "torch_version": "2.16.0",
            "sha256": sha256_bytes(self.model_bytes),
        }
        self.fixture_path = self.models / "fixture.json"
        self.fixture_path.write_text(json.dumps(self.fixture_manifest))

        self.repro_manifest = {
            "model_file": "tinycnn.pte",
            "model_sha256": sha256_bytes(self.model_bytes),
            "fixtures": {
                "original": {
                    "input": "input.f32",
                    "input_sha256": sha256_bytes(self.input_bytes),
                    "expected": "expected.f32",
                    "expected_sha256": sha256_bytes(self.expected_bytes),
                }
            },
        }
        self.repro_path = self.models / "reproducibility.json"
        self.repro_path.write_text(json.dumps(self.repro_manifest))

    def run_cli(self, *extra):
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPT),
                "--models-dir",
                str(self.models),
                "--manifest",
                str(self.fixture_path),
                "--reproducibility",
                str(self.repro_path),
                *extra,
            ],
            capture_output=True,
            text=True,
            check=False,
        )

    def test_valid_manifests_pass(self):
        fixture = VF.verify_fixture_manifest(self.models, self.fixture_path)
        self.assertEqual(fixture["model"], "tinycnn.pte")
        self.assertEqual(fixture["model_sha256"], sha256_bytes(self.model_bytes))
        self.assertEqual(VF.verify_reproducibility_manifest(self.models, self.repro_path), 1)

    def test_wrong_model_hash_fails(self):
        self.model_bytes = b"changed-model" * 4
        (self.models / "tinycnn.pte").write_bytes(self.model_bytes)
        with self.assertRaises(VF.FixtureError) as context:
            VF.verify_fixture_manifest(self.models, self.fixture_path)
        self.assertIn("fixture manifest mismatch", str(context.exception))

    def test_missing_model_fails(self):
        (self.models / "tinycnn.pte").unlink()
        with self.assertRaises(VF.FixtureError) as context:
            VF.verify_fixture_manifest(self.models, self.fixture_path)
        self.assertIn("missing fixture", str(context.exception))
        self.assertIn("tinycnn.pte", str(context.exception))

    def test_wrong_input_size_fails(self):
        (self.models / "input.f32").write_bytes(b"\x00" * 8)
        with self.assertRaises(VF.FixtureError) as context:
            VF.verify_fixture_manifest(self.models, self.fixture_path)
        self.assertIn("input.f32", str(context.exception))

    def test_missing_manifest_key_fails(self):
        del self.fixture_manifest["sha256"]
        self.fixture_path.write_text(json.dumps(self.fixture_manifest))
        with self.assertRaises(VF.FixtureError) as context:
            VF.verify_fixture_manifest(self.models, self.fixture_path)
        self.assertIn("missing key: sha256", str(context.exception))

    def test_missing_manifest_file_fails(self):
        self.fixture_path.unlink()
        with self.assertRaises(VF.FixtureError) as context:
            VF.verify_fixture_manifest(self.models, self.fixture_path)
        self.assertIn("missing fixture manifest", str(context.exception))

    def test_reproducibility_mismatch_fails(self):
        (self.models / "expected.f32").write_bytes(b"\x01" * 40)
        with self.assertRaises(VF.FixtureError) as context:
            VF.verify_reproducibility_manifest(self.models, self.repro_path)
        self.assertIn("fixture mismatch for expected.f32", str(context.exception))

    def test_cli_valid_exits_zero(self):
        result = self.run_cli()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("fixture verification passed", result.stdout)
        self.assertIn("1 fixture pairs", result.stdout)

    def test_cli_missing_model_exits_nonzero(self):
        (self.models / "tinycnn.pte").unlink()
        result = self.run_cli()
        self.assertEqual(result.returncode, 2)
        self.assertIn("fixture verification FAILED", result.stderr)
        self.assertIn("missing fixture", result.stderr)

    def test_cli_corrupt_fixture_exits_nonzero(self):
        (self.models / "input.f32").write_bytes(b"\xff" * len(self.input_bytes))
        result = self.run_cli()
        self.assertEqual(result.returncode, 2)
        self.assertIn("fixture mismatch for input.f32", result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
