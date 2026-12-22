# 10. Phased Implementation Roadmap

## Phase 0 — Research & feasibility (this deliverable)
Capability audit, architecture, PRD, model/licensing report, manifest spec, UI/UX, budgets, privacy,
test matrix, risks. **Gate:** owner review/approval before large implementation.

## Phase 1 — Consumer camera foundation (iOS first)
- Rebrand/pivot Face Lab → EdgeFlow Lens; five-tab shell (Camera/Discover/Create/Gallery/Models) + Settings.
- Real iOS build from published `@harsimranjit/edgeflow-sdk@2.2.x` plugin; M0 native facade + FaceMesh view.
- Product Camera: front camera, FaceMesh overlay, 3–5 real landmark-driven filters (glasses/hat/paint/neon), intensity/position, pause/resume, no-face clear, permission/error UX; photo capture locally; basic gallery.
- Models marketplace Phase 1: real local catalog/mock backend with manifests, download/verify sha256/install/delete for supported `.pte` packs; bundled FaceMesh labeled not M1/M2 verified; TinyCNN/FaceMesh M0 smoke runs only under Settings→Diagnostics (not main UX).
- Device evidence on iPhone 18 Pro (Release): cold start, permission grant/deny, no-face, filters, pause/resume/stop/restart, background/foreground, 1–5 min soak, measured FPS/latency/drops/memory.
**Gate:** real filters + live FaceMesh + store flow work on device; no fake EdgeFlow features.

## Phase 2 — Multi-model photography
- Export LRASPP (primary) / DeepLabV3 + SSDLite + MobileNetV3 `.pte` scripts/fixtures; device benchmark.
- Package next release: generic native camera/frame + predictor branch API + render hook; or platform-native segmentation adapter clearly labeled.
- Background blur/replace, portrait cutout, object/scene categories, AI Photo Coach measurable suggestions, multi-model composition (only call M5/M6 if public APIs ship; otherwise label app-side).

## Phase 3 — Visual intelligence
- OCR/QR/document scanner platform-native (Vision/ML Kit); local history/copy/share.
- Object cutout/stickers via Vision subject lifting (EdgeFlow matting only after license/export).
- Local embeddings only after commercially cleared model; Smart Memories categories/search + user-controlled cancellable indexing.

## Phase 4 — Advanced creative studio
- Hand gestures/pose (compare single models vs Holistic), depth effects on-demand/depth-capable devices, video recording with live filters + post effects, smart video creator, pet/travel lens features.

## Phase 5 — Runtime integration maturity
- Adopt public EdgeFlow M1/M2/M3 store/trust/resolver, M4 sessions, M5 admission, M6 DAG, M7 telemetry, M9 reliability, M10 streaming as they are actually exported; remove app-side stand-ins where replaced; update capability matrix/evidence.

## Phase 6 — Device acceptance & distribution
- Full physical-device matrix (iPhone 18 Pro; named Android when available), interruptions, thermal/memory, storage, download recovery, video, repeated start/stop; Release evidence; npm/package release hygiene; Android native module publication only after device evidence.