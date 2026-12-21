# Large-workload exports (experimental)

Two larger real models were exported to ExecuTorch through the same pattern as the FaceMesh example
(`scripts/export_*.py` → `models/<name>.pte` + fixtures + `models/<name>_fixture.json`). They are
**experimental utilities**, not part of the M0 gate: the host Debug build links *portable* ExecuTorch
kernels without optimisation, so one forward pass of ResNet-50 at 224×224 did not finish within 590 s
on this machine (DeepLabV3 at 520×520 is heavier still). No golden-parity result through EdgeFlow is
claimed for them yet.

| Model | Script | Params | Input → output | `.pte` size | Status |
|---|---|---|---|---|---|
| torchvision **ResNet-50** (`ResNet50_Weights.IMAGENET1K_V2`) | `scripts/export_resnet50.py` | 25,557,032 | `[1,3,224,224]` RGB → `[1,1000]` logits | 102,520,112 B | exported; host gate not yet practical in Debug portable kernels |
| torchvision **DeepLabV3-MobileNetV3-Large** (`DeepLabV3_MobileNet_V3_Large_Weights.DEFAULT`) | `scripts/export_deeplabv3.py` | 11,029,328 | `[1,3,520,520]` RGB → `[1,21,520,520]` Pascal VOC logits | 44,339,832 B | exported; same limitation |

What is committed: the export scripts and `models/resnet50_fixture.json`,
`models/deeplabv3_fixture.json` (checkpoint sha256, input/output hashes, shapes, torch/ExecuTorch
versions, `.pte` sha256/size). Weights and `.pte`/`.f32` binaries are **not** committed (torch.hub
cache / `models/*.pte`, `models/*.f32` are gitignored). Both checkpoints are downloaded from
`download.pytorch.org` (torchvision BSD-3-Clause).

To turn either into a gated example:

1. Build or use **Release** ExecuTorch libraries with `optimized`/`XNNPACK` kernels (the Apple
   prebuilt slices in `examples/facemesh-rn-app/scripts/build-ios-runtime.sh` include
   `kernels_optimized`; Android needs the equivalent AAR/so).
2. Re-run the C11 public-ABI gate with a Release runtime and record cold load / cold inference / warm
   mean metrics (the adapter sizes planned buffers from ExecuTorch `MethodMeta`; the 4 MiB method /
   1 MiB temp defaults apply to non-planned allocations and should be checked with these models).
3. For DeepLabV3 on the example app, add a native camera view that renders the `[21,520,520]` argmax
   mask as a colour overlay (the FaceMesh `EdgeFlowCameraView.mm` pattern).
