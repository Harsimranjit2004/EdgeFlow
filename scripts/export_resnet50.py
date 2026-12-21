#!/usr/bin/env python3
"""Export torchvision ResNet-50 (ImageNet, 1000 classes) to ExecuTorch.

Large-workload example for EdgeFlow: a real pretrained 25.6M-parameter CNN with a
224x224 float32 input (602,112 bytes) and 1000 logits (4,000 bytes) output.

Source model: torchvision ``resnet50`` with ``ResNet50_Weights.IMAGENET1K_V2``
(BSD-3-Clause torchvision; weights downloaded from download.pytorch.org and
cached by torch.hub, NOT committed to this repository).  The fixture records the
cached checkpoint's sha256.

Contract
--------
input  [1, 3, 224, 224] float32 RGB in [0, 1] (deterministic rand, seed 0)
output [1, 1000] float32 ImageNet logits

Run from the repository root with a Python that has torch + torchvision +
executorch==1.5.0 (e.g. `.venv/bin/python scripts/export_resnet50.py`).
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
from torchvision.models import ResNet50_Weights, resnet50  # noqa: E402

INPUT_SHAPE = (1, 3, 224, 224)
OUTPUT_SHAPE = (1, 1000)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description="Export torchvision ResNet-50 to EdgeFlow .pte fixtures")
    parser.add_argument("--out-dir", default=str(ROOT / "models"))
    args = parser.parse_args()

    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    weights = ResNet50_Weights.IMAGENET1K_V2
    model = resnet50(weights=weights).eval()
    params = sum(p.numel() for p in model.parameters())
    checkpoint = Path(torch.hub.get_dir()) / "checkpoints" / Path(weights.url).name
    checkpoint_sha = sha256_file(checkpoint) if checkpoint.is_file() else None

    generator = torch.Generator(device="cpu").manual_seed(0)
    x = torch.rand(*INPUT_SHAPE, generator=generator, dtype=torch.float32)
    with torch.no_grad():
        y = model(x)
    if tuple(y.shape) != OUTPUT_SHAPE:
        print(f"unexpected eager output shape {tuple(y.shape)}", file=sys.stderr)
        return 1

    print("exporting ResNet-50 to ExecuTorch (torch.export + edge lowering)...", flush=True)
    started = time.time()
    exported = torch.export.export(model, (x,))
    program = to_edge_transform_and_lower(exported).to_executorch()
    elapsed = time.time() - started

    pte = out / "resnet50.pte"
    pte.write_bytes(program.buffer)
    (out / "resnet50_input.f32").write_bytes(x.numpy().astype("<f4").tobytes())
    (out / "resnet50_expected.f32").write_bytes(y.numpy().astype("<f4").tobytes())

    fixture = {
        "name": "resnet50",
        "source": {
            "model": "torchvision resnet50, ResNet50_Weights.IMAGENET1K_V2",
            "url": weights.url,
            "checkpoint_file": Path(weights.url).name,
            "checkpoint_sha256": checkpoint_sha,
            "torchvision_version": torchvision.__version__,
            "license": "BSD-3-Clause (torchvision); ImageNet-pretrained weights from PyTorch",
        },
        "parameters": params,
        "input_shape": list(INPUT_SHAPE),
        "input_sha256": sha256_file(out / "resnet50_input.f32"),
        "output_shape": list(OUTPUT_SHAPE),
        "output_sha256": sha256_file(out / "resnet50_expected.f32"),
        "dtype": "float32",
        "byte_order": "little",
        "method": "forward",
        "torch_version": torch.__version__,
        "executorch_version": "1.5.0",
        "export_seconds": round(elapsed, 2),
        "pte_sha256": sha256_file(pte),
        "pte_bytes": pte.stat().st_size,
    }
    (out / "resnet50_fixture.json").write_text(json.dumps(fixture, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {pte} ({pte.stat().st_size} bytes, params={params}, export {elapsed:.1f}s)")
    print(f"input {tuple(x.shape)} expected {tuple(y.shape)} logits[0]={y[0, 0].item():.4f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
