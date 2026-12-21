#!/usr/bin/env python3
"""Export torchvision DeepLabV3-MobileNetV3-Large (Pascal VOC, 21 classes) to ExecuTorch.

Large-workload / visual example for EdgeFlow: semantic segmentation with a
520x520 RGB input (3.24 MB float32) and a 21x520x520 logits output (22.7 MB).

Source model: torchvision ``deeplabv3_mobilenet_v3_large`` with
``DeepLabV3_MobileNet_V3_Large_Weights.DEFAULT`` (BSD-3-Clause torchvision;
weights downloaded from download.pytorch.org and cached by torch.hub, NOT
committed to this repository).  The fixture records the cached checkpoint's
sha256.

Contract
--------
input  [1, 3, 520, 520] float32 RGB in [0, 1] (deterministic rand, seed 0)
output [1, 21, 520, 520] float32 Pascal VOC logits (background + 20 classes)

The upstream forward returns a dict ``{"out": tensor}``; the wrapper below
returns the single logits tensor that the EdgeFlow ABI expects.

Run from the repository root with a Python that has torch + torchvision +
executorch==1.5.0 (e.g. `.venv/bin/python scripts/export_deeplabv3.py`).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

import torch  # noqa: E402
import torchvision  # noqa: E402
from executorch.exir import to_edge_transform_and_lower  # noqa: E402
from torchvision.models.segmentation import (  # noqa: E402
    DeepLabV3_MobileNet_V3_Large_Weights,
    deeplabv3_mobilenet_v3_large,
)

INPUT_SHAPE = (1, 3, 520, 520)
OUTPUT_SHAPE = (1, 21, 520, 520)
VOC_CLASSES = [
    "background", "aeroplane", "bicycle", "bird", "boat", "bottle", "bus", "car",
    "cat", "chair", "cow", "diningtable", "dog", "horse", "motorbike", "person",
    "pottedplant", "sheep", "sofa", "train", "tv",
]


class DeepLabV3EdgeFlow(torch.nn.Module):
    """Single-output wrapper matching the EdgeFlow C ABI (one tensor in, one out)."""

    def __init__(self, model: torch.nn.Module) -> None:
        super().__init__()
        self.model = model

    def forward(self, image: torch.Tensor) -> torch.Tensor:
        return self.model(image)["out"]


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description="Export DeepLabV3-MobileNetV3-Large to EdgeFlow .pte fixtures")
    parser.add_argument("--out-dir", default=str(ROOT / "models"))
    args = parser.parse_args()

    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    weights = DeepLabV3_MobileNet_V3_Large_Weights.DEFAULT
    net = deeplabv3_mobilenet_v3_large(weights=weights).eval()
    wrapper = DeepLabV3EdgeFlow(net).eval()
    params = sum(p.numel() for p in net.parameters())
    checkpoint = Path(torch.hub.get_dir()) / "checkpoints" / Path(weights.url).name
    checkpoint_sha = sha256_file(checkpoint) if checkpoint.is_file() else None

    generator = torch.Generator(device="cpu").manual_seed(0)
    x = torch.rand(*INPUT_SHAPE, generator=generator, dtype=torch.float32)
    with torch.no_grad():
        y = wrapper(x)
    if tuple(y.shape) != OUTPUT_SHAPE:
        print(f"unexpected eager output shape {tuple(y.shape)}", file=sys.stderr)
        return 1

    print("exporting DeepLabV3-MobileNetV3-Large to ExecuTorch (torch.export + edge lowering)...", flush=True)
    started = time.time()
    exported = torch.export.export(wrapper, (x,))
    program = to_edge_transform_and_lower(exported).to_executorch()
    elapsed = time.time() - started

    pte = out / "deeplabv3_mobilenet_v3.pte"
    pte.write_bytes(program.buffer)
    (out / "deeplabv3_input.f32").write_bytes(x.numpy().astype("<f4").tobytes())
    (out / "deeplabv3_expected.f32").write_bytes(y.numpy().astype("<f4").tobytes())

    fixture = {
        "name": "deeplabv3_mobilenet_v3",
        "source": {
            "model": "torchvision deeplabv3_mobilenet_v3_large, DeepLabV3_MobileNet_V3_Large_Weights.DEFAULT",
            "url": weights.url,
            "checkpoint_file": Path(weights.url).name,
            "checkpoint_sha256": checkpoint_sha,
            "torchvision_version": torchvision.__version__,
            "license": "BSD-3-Clause (torchvision); weights from PyTorch",
        },
        "parameters": params,
        "voc_classes": VOC_CLASSES,
        "wrapper": "DeepLabV3EdgeFlow: model(x)['out'] single logits tensor",
        "input_shape": list(INPUT_SHAPE),
        "input_sha256": sha256_file(out / "deeplabv3_input.f32"),
        "output_shape": list(OUTPUT_SHAPE),
        "output_sha256": sha256_file(out / "deeplabv3_expected.f32"),
        "dtype": "float32",
        "byte_order": "little",
        "method": "forward",
        "torch_version": torch.__version__,
        "executorch_version": "1.5.0",
        "export_seconds": round(elapsed, 2),
        "pte_sha256": sha256_file(pte),
        "pte_bytes": pte.stat().st_size,
    }
    (out / "deeplabv3_fixture.json").write_text(json.dumps(fixture, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {pte} ({pte.stat().st_size} bytes, params={params}, export {elapsed:.1f}s)")
    print(f"input {tuple(x.shape)} expected {tuple(y.shape)} logits max={y.max().item():.4f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
