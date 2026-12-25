# Aviator lens asset

- Author: OpenAI Codex, generated procedurally in Blender for EdgeFlow-A08 at the user's request.
- Reference: the user-provided aviator sunglasses image in this conversation.
- Third-party assets: none. No external geometry, logos, images, or texture files are used.
- Coordinate system: meters; +X right, +Y up, +Z toward the viewer. The pivot is at the center of the nose bridge.
- Bounds: 0.1327 m wide × 0.057454 m high × 0.152088 m deep.
- Geometry: three meshes (`frame`, `lenses`, `nose_pads`), 5,384 triangles total; transforms applied.
- Materials: four plain Principled BSDF materials (`rim_gold`, `lens_smoke`, `nose_pad`, `temple_tip`).
- Runtime files: `aviator.glb` and `aviator.usdz` exported from the same Blender scene; `preview.png` is a transparent 512×512 orthographic front render.
- USDZ: Preview Surface materials, lens opacity 0.65, no texture assets.
- License/attribution: no third-party license or attribution applies; created for this project.

## AR variant (aviator_ar.usdz / .glb)

Front-only mesh for ARKit face lenses: temple arms trimmed at the hinge (depth <= 10 mm) and
nose pads removed. ARKit front-camera face tracking has no occlusion mesh, so full temples
show as lines over the cheeks and pads show through the lenses. The SDK ships this variant as
`native/ios/assets/aviator.usdz` (bundle resource name `aviator`); the full model stays here.
