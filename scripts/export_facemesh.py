#!/usr/bin/env python3
"""Export the pretrained MediaPipe Face Mesh (468 landmarks) to ExecuTorch.

Source model
------------
PyTorch port of Google's MediaPipe Face Mesh by Yakhyokhuja Valikhujaev
(https://github.com/yakhyo/mediapipe-face-mesh-onnx, Apache-2.0).  The
architecture lives untranslated in scripts/third_party/facemesh_model.py (with
the upstream LICENSE alongside); the weights are Google's MediaPipe weights,
Apache-2.0, and are NOT committed to this repository:

    curl -L -o weights/face_mesh_192x192.pt \\
      https://github.com/yakhyo/mediapipe-face-mesh-onnx/releases/download/weights/face_mesh_192x192.pt
    sha256 = 58895dacbe3f6a06ed3c5ac766203c9334a53be111f65b4288fdf2afce9cbbe3

Contract
--------
Upstream FaceMeshNet takes RGB float32 in [0, 1], channels-first
[1, 3, 192, 192] (a square face crop, 25% margin) and returns two tensors:
landmarks [1, 468, 3] in 192-crop pixels and a face-presence logit [1, 1].

EdgeFlow's C ABI exposes exactly one input and one output tensor, so the
wrapper below returns ONE float32 tensor [1, 1405]:

    output[0        .. 1403]  468 * (x, y, z) landmarks, MediaPipe canonical order
    output[1404]              face-presence probability (sigmoid of the logit)

Outputs are plain float32 bytes; the fixture records the shapes, dtypes and
sha256 hashes.  Run from the repository root with a Python that has torch and
executorch==1.5.0 installed (e.g. `.venv/bin/python scripts/export_facemesh.py`).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "third_party"))

import torch  # noqa: E402
from executorch.exir import to_edge_transform_and_lower  # noqa: E402

from facemesh_model import FaceMeshNet  # noqa: E402

WEIGHTS_SHA256 = "58895dacbe3f6a06ed3c5ac766203c9334a53be111f65b4288fdf2afce9cbbe3"
INPUT_SHAPE = (1, 3, 192, 192)
OUTPUT_SHAPE = (1, 468 * 3 + 1)  # (1, 1405)
LANDMARK_COUNT = 468
UPSTREAM_REPO = "https://github.com/yakhyo/mediapipe-face-mesh-onnx"


class FaceMeshEdgeFlow(torch.nn.Module):
    """Single-output wrapper matching the EdgeFlow C ABI (one tensor in, one out)."""

    def __init__(self, model: FaceMeshNet) -> None:
        super().__init__()
        self.model = model

    def forward(self, image: torch.Tensor) -> torch.Tensor:
        landmarks, logits = self.model(image)
        presence = torch.sigmoid(logits.reshape(1, 1))
        return torch.cat([landmarks.reshape(1, -1), presence], dim=1)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description="Export MediaPipe Face Mesh to EdgeFlow .pte fixtures")
    parser.add_argument(
        "--weights",
        default=str(ROOT / "ci-out" / "facemesh" / "face_mesh_192x192.pt"),
        help="path to the upstream face_mesh_192x192.pt checkpoint",
    )
    parser.add_argument("--out-dir", default=str(ROOT / "models"))
    args = parser.parse_args()

    weights = Path(args.weights)
    if not weights.is_file():
        print(f"missing weights: {weights}", file=sys.stderr)
        print(f"download from {UPSTREAM_REPO} releases (weights tag), verify sha256 {WEIGHTS_SHA256}", file=sys.stderr)
        return 2
    actual = sha256_file(weights)
    if actual != WEIGHTS_SHA256:
        print(f"weight hash mismatch: expected {WEIGHTS_SHA256}, got {actual}", file=sys.stderr)
        return 2

    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    state = torch.load(weights, map_location="cpu", weights_only=True)
    net = FaceMeshNet()
    net.load_state_dict(state)
    net.eval()
    wrapper = FaceMeshEdgeFlow(net).eval()

    # Deterministic, reproducible input fixture in [0, 1] (RGB crop domain).
    generator = torch.Generator(device="cpu").manual_seed(0)
    x = torch.rand(*INPUT_SHAPE, generator=generator, dtype=torch.float32)
    with torch.no_grad():
        y = wrapper(x)
    if tuple(y.shape) != OUTPUT_SHAPE:
        print(f"unexpected eager output shape {tuple(y.shape)}", file=sys.stderr)
        return 1

    program = to_edge_transform_and_lower(torch.export.export(wrapper, (x,))).to_executorch()
    pte = out / "facemesh.pte"
    pte.write_bytes(program.buffer)
    (out / "facemesh_input.f32").write_bytes(x.numpy().astype("<f4").tobytes())
    (out / "facemesh_expected.f32").write_bytes(y.numpy().astype("<f4").tobytes())

    fixture = {
        "name": "facemesh",
        "source": {
            "model": "MediaPipe Face Mesh (468 3D landmarks), PyTorch port",
            "upstream_repo": UPSTREAM_REPO,
            "upstream_weights": "face_mesh_192x192.pt",
            "upstream_weights_sha256": WEIGHTS_SHA256,
            "architecture_file": "scripts/third_party/facemesh_model.py",
            "license": "Apache-2.0 (weights: Google MediaPipe, Apache-2.0; port: Yakhyokhuja Valikhujaev)",
        },
        "wrapper": "FaceMeshEdgeFlow: landmarks [1,468,3] flattened + sigmoid(presence logit) -> [1,1405]",
        "input_shape": list(INPUT_SHAPE),
        "input_domain": "RGB float32 in [0,1], channels-first; deterministic torch.Generator(seed=0) rand crop",
        "input_sha256": sha256_file(out / "facemesh_input.f32"),
        "output_shape": list(OUTPUT_SHAPE),
        "output_layout": "output[0..1403] = 468*(x,y,z) landmarks in 192-crop pixels; output[1404] = face-presence probability",
        "output_sha256": sha256_file(out / "facemesh_expected.f32"),
        "dtype": "float32",
        "byte_order": "little",
        "method": "forward",
        "torch_version": torch.__version__,
        "executorch_version": "1.5.0",
        "pte_sha256": sha256_file(pte),
        "pte_bytes": pte.stat().st_size,
    }
    (out / "facemesh_fixture.json").write_text(json.dumps(fixture, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {pte} ({pte.stat().st_size} bytes, sha256 {fixture['pte_sha256'][:16]}...)")
    print(f"input {tuple(x.shape)} expected {tuple(y.shape)} presence={float(y[0, -1]):.6f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
