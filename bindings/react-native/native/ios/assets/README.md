# Bundled FaceMesh reference model

- File: `facemesh.pte`
- Size: 2,470,068 bytes
- SHA-256: `01a62af25f9038801edf65e5433348b83d0f40359e4c800114d9fa70e3b2ee8a`
- License: Apache-2.0 (see `FACEMESH_LICENSE.txt`; upstream architecture vendored from MediaPipe Face Mesh)
- Runtime: ExecuTorch 1.5.0 portable kernels, float32
- Input contract: `[1,3,192,192]` float32 RGB in `[0,1]` (channels-first), face crop around Apple Vision face box
- Output contract: `[1,1405]` float32 = 468 landmarks × 3 coordinates + 1 presence score
- Trust status: bundled reference artifact staged from the app bundle into Documents/models on first use. It is NOT signed/verified through the M1/M2 model registry APIs; Face Lab labels it as a bundled reference model, not a trusted/registry-verified install.
