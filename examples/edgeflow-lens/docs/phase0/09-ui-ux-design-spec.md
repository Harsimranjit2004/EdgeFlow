# 9. UI/UX Design Specification

## Design principles
Premium, dark, photography-first; minimal chrome over full-screen camera; large accessible touch targets
(≥44 pt), high contrast, VoiceOver/TalkBack labels/state, reduced-motion-safe transitions; no engineering
jargon in primary UI; advanced runtime info hidden in Settings → Diagnostics; honest unavailable states.

## Navigation (5 tabs)
1. **Camera** (default; cold-start directly to camera, permission requested only on first Start/live action).
2. **Discover** — Visual Search, Lens Scanner (OCR/QR), Travel/Pet categories; camera-driven sheets.
3. **Create** — Studio: cutouts/stickers, background replace, photo coach/collage; local creations.
4. **Gallery** — Smart Memories local grid, search/filter chips, albums, before/after, delete/export.
5. **Models** — creative pack marketplace (not package manager): effect/model cards, installed/update state, storage; Settings gear includes privacy + Diagnostics.

## Camera screen
- Full-bleed front/rear preview; top: flash/camera switch + mode pill (AR · Portrait · Coach · Scan); active camera indicator dot + `CAMERA ACTIVE`/`PAUSED`.
- Bottom carousel: effect thumbnails (None, Glasses, Hat, Face Paint, Neon, Background Blur/Replace…), filter intensity slider, capture button, gallery thumbnail; long-press for effect settings/position/intensity.
- Controls: Start/Pause/Resume/Stop; hand-gesture hint toggle; no-face state shows subtle “Show your face to try this effect” and clears overlay immediately.
- Errors as human copy (permission, camera unavailable, model unavailable, download needed, interruption); retry CTA; no raw errors.

## Portrait/Studio
Before/after press-and-hold; blur slider; background presets; cutout sticker editor with transparent PNG export/share; subject highlight; processing indicator/cancel.

## Photo Coach
Non-blocking pill chips (“Move closer”, “Improve lighting”, “Center the subject”, “Hold still”, “Group photo detected”, “Good framing”) driven by measurable signals; no numeric score unless validated.

## Lens Scanner
Document auto-capture, crop/perspective, OCR result sheet with copy/share/save; QR/barcode open-link safety; local history; clear “processed on device” label; translation/enrichment optional & explicitly online.

## Models marketplace
Cards: preview, name, one-line benefit, size, installed/update/downloaded status; detail sheet with license/attribution/size/version/compatibility; explicit download progress/cancel/retry; storage bar; no technical manifest fields outside “Details”.

## Gallery / Smart Memories
Grid with category chips (People? avoid identity; use “Portrait”, “Pets”, “Food”, “Documents”, “Outdoors”); local search; analysis progress/cancel; delete/export; privacy notice; edited vs original badge.

## Accessibility & motion
Minimum 44×44 hit areas; labels for all icon buttons; focus order; color-independent state; respect Reduce Motion (fade instead of spring/scale); captions/copy for errors; camera effects never rely on color alone.
