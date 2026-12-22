#!/usr/bin/env python3
"""Generate the EdgeFlow Lens development-signed Face Mesh manifest (M2 trust asset).

Uses the real EdgeFlow core (scripts/lens_manifest_tool) for the canonical manifest
digest and signed-payload bytes, then signs the payload with a fixed, publicly-known
*development* Ed25519 key. This is a demo trust root for EdgeFlow Lens, NOT a
production publisher key: the seed is in this file on purpose so the asset is
reproducible and the app's pinned root matches the shipped signature.
"""
from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "examples" / "edgeflow-lens" / "assets" / "trust"
TOOL = Path(os.environ.get("LENS_MANIFEST_TOOL", "/tmp/lens_manifest_tool"))

PUBLISHER = "org.edgeflow.lens"
KEY_ID = "lens-dev-1"
METADATA_VERSION = 1
ROLLBACK_EPOCH = 1
ISSUED_AT = 1766000000
EXPIRES_AT = 1900000000
DEV_SEED = bytes([0x5A]) * 32

FACEMESH = {
    "modelId": "org.edgeflow.facemesh",
    "version": 1,
    "variant": "fp32",
    "precision": "fp32",
    "backend": "cpu",
    "quality": "",
    "license": "Apache-2.0",
    "sbomRef": "",
    "artifacts": [
        {
            "path": "facemesh.pte",
            "sizeBytes": 2470068,
            "sha256": "01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a",
        }
    ],
    "input": {"dtype": "float32", "dims": [1, 3, 192, 192]},
    "output": {"dtype": "float32", "dims": [1, 1405]},
    "constraints": {
        "format": "pte",
        "minAbiVersion": 1,
        "runtime": {"major": 1, "minor": 5, "patch": 0},
        "runtimeId": "executorch",
        "requiredPrecision": "fp32",
        "requiredBackend": "cpu",
        "requiredOps": [],
        "requiredCapabilities": 0,
    },
}


def public_hex(key: Ed25519PrivateKey) -> str:
    raw = key.public_key().public_bytes(
        encoding=serialization.Encoding.Raw, format=serialization.PublicFormat.Raw
    )
    return raw.hex()


def main() -> int:
    if not TOOL.is_file():
        print(f"missing helper tool {TOOL}; compile scripts/lens_manifest_tool.cpp first", file=sys.stderr)
        return 1
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        manifest_path = Path(tmp) / "facemesh.manifest.json"
        manifest_path.write_text(json.dumps(FACEMESH, indent=2) + "\n")
        out = subprocess.run(
            [
                str(TOOL), "payload", str(manifest_path), PUBLISHER,
                str(METADATA_VERSION), str(ROLLBACK_EPOCH), str(ISSUED_AT), str(EXPIRES_AT),
            ],
            check=True, capture_output=True, text=True, env={**os.environ, "DYLD_LIBRARY_PATH": str(ROOT / "build" / "core")},
        )
        info = json.loads(out.stdout)
        payload = base64.b64decode(info["payloadBase64"])
        key = Ed25519PrivateKey.from_private_bytes(DEV_SEED)
        signature = key.sign(payload)

        signed = {
            "manifest": FACEMESH,
            "publisherId": PUBLISHER,
            "metadataVersion": METADATA_VERSION,
            "rollbackEpoch": ROLLBACK_EPOCH,
            "issuedAt": ISSUED_AT,
            "expiresAt": EXPIRES_AT,
            "signatures": [
                {"keyId": KEY_ID, "algorithm": "ed25519", "signature": signature.hex()}
            ],
        }
        root = [
            {
                "publisherId": PUBLISHER,
                "keyId": KEY_ID,
                "algorithm": "ed25519",
                "publicKey": public_hex(key),
                "keyState": "active",
            }
        ]
        signed_path = OUT / "facemesh.signed.json"
        root_path = OUT / "facemesh.root.json"
        manifest_out = OUT / "facemesh.manifest.json"
        signed_path.write_text(json.dumps(signed, indent=2) + "\n")
        root_path.write_text(json.dumps(root, indent=2) + "\n")
        manifest_out.write_text(json.dumps(FACEMESH, indent=2) + "\n")

        # Verify the asset with the real core before finishing.
        verify = subprocess.run(
            [str(TOOL), "verify", str(signed_path), str(root_path), "1770000000", str(Path(tmp) / "trust")],
            check=True, capture_output=True, text=True, env={**os.environ, "DYLD_LIBRARY_PATH": str(ROOT / "build" / "core")},
        )
        verdict = json.loads(verify.stdout)
        print("manifestDigest:", info["manifestDigest"])
        print("publicKey:", root[0]["publicKey"])
        print("verdict:", verdict["verdict"], "(1 = trusted), validSignatures:", verdict["validSignatures"])
        if verdict["verdict"] != 1:
            print("signature verification failed", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
