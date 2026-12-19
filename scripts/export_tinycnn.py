from pathlib import Path
import hashlib, json, torch
from executorch.exir import to_edge_transform_and_lower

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

torch.manual_seed(0)
model = TinyCNN().eval()
x = torch.randn(1, 3, 32, 32)
with torch.no_grad():
    y = model(x)
program = to_edge_transform_and_lower(torch.export.export(model, (x,))).to_executorch()
out = Path(__file__).resolve().parents[1] / 'models'
out.mkdir(exist_ok=True)
pte = out / 'tinycnn.pte'
pte.write_bytes(program.buffer)
(out / 'input.f32').write_bytes(x.numpy().astype('<f4').tobytes())
(out / 'expected.f32').write_bytes(y.numpy().astype('<f4').tobytes())
(out / 'fixture.json').write_text(json.dumps({
    'input_shape': list(x.shape), 'output_shape': list(y.shape),
    'dtype': 'float32', 'byte_order': 'little', 'method': 'forward',
    'torch_version': torch.__version__, 'sha256': hashlib.sha256(pte.read_bytes()).hexdigest()
}, indent=2))
print(y, pte.stat().st_size)
