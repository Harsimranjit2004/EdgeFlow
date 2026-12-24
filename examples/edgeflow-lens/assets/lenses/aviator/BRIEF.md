# Blender brief — "Aviator 3D" lens for EdgeFlow Lens (iOS ARKit face anchor)

Deliver 3 files into THIS folder (`examples/edgeflow-lens/assets/lenses/aviator/`):

1. `aviator.usdz`  ← the runtime asset (RealityKit / SceneKit on iOS)
2. `aviator.glb`   ← editable source (keep in sync with the USDZ)
3. `preview.png`   ← 512×512 transparent PNG, front view, for the effect pill in the app

## Hard requirements (checklist)

- **Units/scale:** meters, real-world size. Bounding box width **0.13–0.145 m** (face width ~0.14 m),
  height 0.045–0.06 m, depth 0.14–0.16 m. Apply all transforms (Scale = 1, Rotation = 0) before export.
- **Pivot/origin:** center of the nose bridge (where it rests on the nose), at eye-line height.
- **Orientation:** glasses face **+Z** (toward the viewer), **+Y up**, +X right. No tilt in the rest pose.
- **Geometry:** join to **3 meshes max** — `frame` (rims, bridge, temples, hinges), `lenses`, `nose_pads`.
  Target **≤ 20,000 triangles total**. No armature, no shape keys, no animation, no cameras/lights/empties.
- **Materials:** 4 simple Principled BSDF materials, **no external textures** (plain color factors only, so USDZ needs no image packing):
  - `rim_gold` — metallic 1.0, roughness ~0.25, base color warm gold (~#B8862E)
  - `lens_smoke` — near-black (#0B0E12), roughness ~0.1, **alpha 0.65** (visible smoke tint; keep opacity so
    it survives USDZ Preview Surface — do NOT rely on glTF only)
  - `nose_pad` — grey silicone, roughness ~0.6
  - `temple_tip` — near-black acetate, roughness ~0.5
  Avoid rely-on-only glTF `KHR_materials_clearcoat` / `KHR_materials_transmission` for the final USDZ;
  use plain Principled base color/metallic/roughness/alpha.
- **USDZ export (Blender 5.x):** after joining/applying:
  `bpy.ops.wm.usd_export(filepath="…/aviator.usdz", export_materials=True, generate_preview_surface=True, export_animation=False)`
  Verify the file opens (Quick Look on macOS) and renders with the gold rim + smoke lenses.
- **GLB export:** `bpy.ops.export_scene.gltf(filepath="…/aviator.glb", export_format="GLB")`
  (single file, no external .bin/textures).
- **preview.png:** transparent background, orthographic front camera, 512×512, padded ~8%.

## Do NOT

- Do not include the existing `.blend` in the app; only the 3 files above go into the repo folder.
- No logos/brand marks on the lenses. No third-party asset without a note in `NOTES.md` (author, license,
  attribution) — add `NOTES.md` next to the 3 files.

## Self-check before handing back

- `aviator.usdz` size is sane (< 1 MB ideally) and opens in macOS Quick Look.
- BBox printed by Blender matches the ranges above; origin at bridge center.
- Triangle count ≤ 20k; materials count = 4; no images/textures listed in the USDZ.
