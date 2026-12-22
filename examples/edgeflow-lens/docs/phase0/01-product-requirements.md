# 1. Product Requirements — EdgeFlow Lens

## Vision
A private, offline-first AI camera and visual creativity app combining AR camera effects,
portrait studio tools, visual understanding, scanning, local memories and creative editing.
Intelligence runs on-device wherever practical; EdgeFlow executes supported models and the UI
is transparent about EdgeFlow vs platform-native execution.

## Users & jobs
- Everyday users taking better selfies/photos with live guidance and effects.
- Creators making stickers/cutouts and edited clips without cloud upload.
- Privacy-conscious users who want local gallery organisation/search and offline use.
- Travellers/pet owners using camera lens features (read text, identify broad categories,
  pet portraits).
- Non-goal: face recognition/identity, emotion inference, sensitive-attribute inference,
  social network, mandatory account, cloud inference.

## Primary navigation
**Camera · Discover · Create · Gallery · Models** (Camera primary and fast-start).

## Module requirements & acceptance intent
| Module | Must-have product behaviour | Honest dependency |
|---|---|---|
| A Live AR Camera | front/rear camera; face landmarks; glasses/hats/paint/animated effects; multi-face; intensity/position; pause/resume; switch camera; graceful no-face; optional hand/pose | FaceMesh works now via package reference view (single-face mask/overlay; multi-face/filter rendering/hand/pose need package/native work; MediaPipe mobile tasks are platform/native or convertible models) |
| B Portrait/Cinematic | person segmentation, blur/replace, cutout, subject highlight, intensity, before/after; depth optional on-demand | segmentation model must be exported to EdgeFlow `.pte` and a generic native camera/render path added; LRASPP/DeepLabV3 originals downloaded |
| C AI Photo Coach | framing/centering/group/lighting/blur/sharpness/visibility/stability tips with measurable definitions | face/landmark + quality signals; no invented scores; platform Vision can cover some metrics clearly labeled |
| D Visual Search | object detection/tracking, scene classification, broad-category suggestions, local similarity search | SSDLite/MobileNet exported models + native camera path; embeddings need a commercially cleared model |
| E Lens Scanner | document capture, OCR, QR/barcode, receipts, text extract/copy/share, local history | Apple Vision/VisionKit iOS, ML Kit Android; EdgeFlow only for portable exported models |
| F Creative Object Studio | tap-to-select mask, remove/replace background, transparent PNG sticker, effects, save/share | platform Vision/ML Kit subject segmentation initially; MobileSAM needs license review & is not for live continuous inference |
| G Smart Memories | local gallery, auto categories, similar search, albums, before/after, delete/export, user-controlled cancellable analysis | on-device embeddings/classification; no face identity/name; metadata in app-private storage |
| H Smart Video Creator | record with live filters, face/people/segmentation effects, clip suggestions, post effects/export | bounded frame queue, timestamps, cancellation; AVFoundation/MediaCodec; heavy native + package work |
| I Travel/Everyday Lens | signs/menus, addresses/phones, text extraction, land category hints, save discoveries, optional online translate clearly labelled | OCR platform-native; category hints from MobileNet/SSDLite; translation optional |
| J Pet/Animal Lens | animal detection, pet portraits, subject effects, pet photo categories, pose if evaluated | detector/classifier labels; no arbitrary species/tracking claim until evaluated |
| K Model/Effect Store | browse/download/verify/install/update/uninstall/recover interrupted/incompatible detection/storage/offline; manifest fields per spec | SDK M1/M2/M3 gated in JS; Phase 1 can implement app pack store + verified download via M0 native predictor path, but cannot claim EdgeFlow trust integration |

## Product constraints
- No mandatory account; offline after install; no hidden image collection; no raw image content
  in diagnostics; delete/export local data; explicit permissions; visible camera/mic indicators.
- Prefer few well-integrated models over many. Do not run overlapping face/hand/pose models
  without measured reason; choose individual vs Holistic only after device comparison.
- Never call app-side orchestration an EdgeFlow scheduler/DAG/session/telemetry API.
- Model weights licenses are separate from code licenses; no MobileCLIP commercial use until
  confirmed; no emotion/identity/sensitive-attribute inference.

## Release gates
Phase 0 approved → Phase 1 consumer foundation built and device-verified on named iPhone →
multi-model Phase 2 only after generic native camera/predictor + segmentation path exists or a
clearly labelled platform-native implementation is approved → later phases gated by real model
conversion, licensing and physical-device evidence (iPhone 18 Pro; Android when a device is attached).
