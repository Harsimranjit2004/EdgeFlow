#!/usr/bin/env python3
"""Generate deterministic TinyCNN input/reference pairs and a hash manifest."""

import hashlib
import json
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / "models"


class TinyCNN(torch.nn.Module):
    def __init__(self):
        super().__init__()
        self.c1 = torch.nn.Conv2d(3, 16, 3, padding=1)
        self.c2 = torch.nn.Conv2d(16, 32, 3, padding=1)
        self.pool = torch.nn.AdaptiveAvgPool2d(1)
        self.fc = torch.nn.Linear(32, 10)

    def forward(self, x):
        x = torch.relu(self.c1(x))
        x = torch.max_pool2d(x, 2)
        x = torch.relu(self.c2(x))
        return self.fc(self.pool(x).flatten(1))


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write_pair(model, name: str, tensor: torch.Tensor, preserve=False):
    tensor = tensor.detach().to(dtype=torch.float32, device="cpu").contiguous()
    expected = model(tensor)
    input_path = MODELS / f"input_{name}.f32"
    expected_path = MODELS / f"expected_{name}.f32"
    input_path.write_bytes(tensor.numpy().astype("<f4", copy=False).tobytes())
    expected_path.write_bytes(expected.numpy().astype("<f4", copy=False).tobytes())
    return {
        "input": input_path.name,
        "input_shape": list(tensor.shape),
        "input_dtype": "float32",
        "input_sha256": sha256(input_path),
        "expected": expected_path.name,
        "output_shape": list(expected.shape),
        "output_dtype": "float32",
        "expected_sha256": sha256(expected_path),
        "bytes_little_endian": True,
    }


def main():
    MODELS.mkdir(exist_ok=True)
    original_manifest = json.loads((MODELS / "fixture.json").read_text())
    pte_path = MODELS / "tinycnn.pte"
    if sha256(pte_path) != original_manifest["sha256"]:
        raise SystemExit("tinycnn.pte does not match models/fixture.json SHA-256")

    torch.manual_seed(0)
    model = TinyCNN().eval()
    if next(model.parameters()).dtype != torch.float32:
        raise SystemExit("TinyCNN parameters must be Float32")

    original_input_path = MODELS / "input.f32"
    original_expected_path = MODELS / "expected.f32"
    original_input = np.fromfile(original_input_path, dtype="<f4")
    if original_input.size != 3072 or original_expected_path.stat().st_size != 40:
        raise SystemExit("Existing original fixture has an unexpected size")
    original_tensor = torch.from_numpy(original_input.copy()).reshape(1, 3, 32, 32)
    with torch.no_grad():
        reconstructed_output = model(original_tensor).numpy().astype("<f4")
    reference_output = np.fromfile(original_expected_path, dtype="<f4")
    if not np.allclose(reconstructed_output, reference_output,
                       rtol=0.0, atol=1e-7):
        raise SystemExit(
            "Seeded PyTorch reference does not match the existing exported-model reference; "
            "refusing to replace the original artifacts"
        )

    generator = torch.Generator(device="cpu").manual_seed(20250308)
    fixtures = {
        "original": original_tensor,
        "zeros": torch.zeros((1, 3, 32, 32), dtype=torch.float32),
        "ones": torch.ones((1, 3, 32, 32), dtype=torch.float32),
        "seeded_random": torch.randn((1, 3, 32, 32), generator=generator),
        "second": torch.linspace(-1.0, 1.0, 3072, dtype=torch.float32)
        .reshape(1, 3, 32, 32),
    }
    entries = {}
    with torch.inference_mode():
        for name, tensor in fixtures.items():
            entries[name] = write_pair(model, name, tensor)

    manifest = {
        "model": "TinyCNN",
        "method": original_manifest["method"],
        "model_file": "tinycnn.pte",
        "model_sha256": sha256(pte_path),
        "source_export_manifest": "fixture.json",
        "torch_version": torch.__version__,
        "numpy_version": np.__version__,
        "seed_model_initialization": 0,
        "seed_seeded_random_input": 20250308,
        "model_mode": "eval",
        "reference_execution": "torch.inference_mode",
        "binary_dtype": "IEEE-754 Float32",
        "binary_byte_order": "little-endian",
        "input_shape": [1, 3, 32, 32],
        "output_shape": [1, 10],
        "fixtures": entries,
    }
    manifest_path = MODELS / "reproducibility.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    print(f"Wrote deterministic fixture manifest: {manifest_path}")
    print(f"Verified existing PTE SHA-256: {manifest['model_sha256']}")


if __name__ == "__main__":
    main()
