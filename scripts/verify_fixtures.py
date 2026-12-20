#!/usr/bin/env python3
"""W6-A02 - verify model and fixture manifests before fixture-dependent tests.

Checks the recorded TinyCNN model hash, the Float32/byte-order contract sizes and
every fixture pair in the reproducibility manifest. Fails closed with a clear
message when a required file is absent or a hash differs; never regenerates.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

REQUIRED_FIXTURE_KEYS = (
    "sha256",
    "input_shape",
    "output_shape",
    "dtype",
    "byte_order",
    "method",
    "torch_version",
)
ELEMENT_SIZE = 4  # float32


class FixtureError(RuntimeError):
    """A required fixture or manifest is missing, malformed, or inconsistent."""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def element_count(shape) -> int:
    value = 1
    for dim in shape:
        value *= int(dim)
    return value


def require_file(path: Path, what: str) -> Path:
    if not path.is_file():
        raise FixtureError(f"missing fixture: {path} ({what})")
    return path


def load_json(path: Path, what: str) -> dict:
    if not path.is_file():
        raise FixtureError(f"missing {what}: {path}")
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as error:
        raise FixtureError(f"invalid JSON in {what} {path}: {error}") from error


def verify_fixture_manifest(models_dir: Path, manifest_path: Path) -> dict:
    manifest = load_json(manifest_path, "fixture manifest")
    for key in REQUIRED_FIXTURE_KEYS:
        if key not in manifest:
            raise FixtureError(f"fixture manifest {manifest_path} is missing key: {key}")
    if str(manifest["dtype"]) != "float32":
        raise FixtureError(
            f"fixture manifest {manifest_path} declares unsupported dtype: {manifest['dtype']}"
        )
    if str(manifest["byte_order"]) != "little":
        raise FixtureError(
            f"fixture manifest {manifest_path} declares unsupported byte order: "
            f"{manifest['byte_order']}"
        )

    model_path = require_file(models_dir / "tinycnn.pte", "model artifact")
    actual_model_sha = sha256_file(model_path)
    expected_model_sha = str(manifest["sha256"]).lower()
    if actual_model_sha != expected_model_sha:
        raise FixtureError(
            f"fixture manifest mismatch for {model_path.name}: "
            f"expected sha256 {expected_model_sha}, got {actual_model_sha}"
        )

    input_path = require_file(models_dir / "input.f32", "input fixture")
    expected_path = require_file(models_dir / "expected.f32", "reference output fixture")
    input_bytes = element_count(manifest["input_shape"]) * ELEMENT_SIZE
    output_bytes = element_count(manifest["output_shape"]) * ELEMENT_SIZE
    if input_path.stat().st_size != input_bytes:
        raise FixtureError(
            f"input fixture {input_path.name} has {input_path.stat().st_size} bytes, "
            f"manifest contract {manifest['input_shape']} needs {input_bytes}"
        )
    if expected_path.stat().st_size != output_bytes:
        raise FixtureError(
            f"reference fixture {expected_path.name} has {expected_path.stat().st_size} bytes, "
            f"manifest contract {manifest['output_shape']} needs {output_bytes}"
        )

    return {
        "model": model_path.name,
        "model_sha256": actual_model_sha,
        "input_sha256": sha256_file(input_path),
        "expected_sha256": sha256_file(expected_path),
        "torch_version": manifest["torch_version"],
        "method": manifest["method"],
    }


def verify_reproducibility_manifest(models_dir: Path, manifest_path: Path) -> int:
    manifest = load_json(manifest_path, "reproducibility manifest")
    model_file = manifest.get("model_file", "tinycnn.pte")
    model_path = require_file(models_dir / model_file, "model artifact")
    if "model_sha256" in manifest:
        actual_model_sha = sha256_file(model_path)
        expected_model_sha = str(manifest["model_sha256"]).lower()
        if actual_model_sha != expected_model_sha:
            raise FixtureError(
                f"reproducibility manifest mismatch for {model_path.name}: "
                f"expected sha256 {expected_model_sha}, got {actual_model_sha}"
            )

    fixtures = manifest.get("fixtures")
    if not isinstance(fixtures, dict) or not fixtures:
        raise FixtureError(f"reproducibility manifest {manifest_path} has no fixtures")

    for name in sorted(fixtures):
        spec = fixtures[name]
        for key in ("input", "expected", "input_sha256", "expected_sha256"):
            if key not in spec:
                raise FixtureError(f"reproducibility fixture '{name}' is missing key: {key}")
        for file_key, hash_key in (("input", "input_sha256"), ("expected", "expected_sha256")):
            path = require_file(models_dir / spec[file_key], f"fixture '{name}'")
            actual = sha256_file(path)
            expected = str(spec[hash_key]).lower()
            if actual != expected:
                raise FixtureError(
                    f"fixture mismatch for {spec[file_key]} ({name}): "
                    f"expected sha256 {expected}, got {actual}"
                )
    return len(fixtures)


def main(argv=None) -> int:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description="Verify EdgeFlow model/fixture manifests")
    parser.add_argument("--models-dir", default=str(root / "models"))
    parser.add_argument("--manifest", default=str(root / "models" / "fixture.json"))
    parser.add_argument("--reproducibility", default=str(root / "models" / "reproducibility.json"))
    args = parser.parse_args(argv)

    models_dir = Path(args.models_dir)
    try:
        fixture = verify_fixture_manifest(models_dir, Path(args.manifest))
        pairs = verify_reproducibility_manifest(models_dir, Path(args.reproducibility))
    except FixtureError as error:
        print(f"fixture verification FAILED: {error}", file=sys.stderr)
        return 2

    print(
        f"fixture verification passed: model {fixture['model']} "
        f"sha256 {fixture['model_sha256']}"
    )
    print(
        f"fixture verification passed: input/expected contract verified "
        f"(torch {fixture['torch_version']}, method {fixture['method']})"
    )
    print(f"reproducibility manifest verified: {pairs} fixture pairs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
