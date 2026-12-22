# 12. Privacy & Security Design

## Principles
- Offline-first; no mandatory account; no cloud inference; no hidden image collection/upload.
- Camera frames, landmarks, embeddings, OCR text and gallery derivatives stay on device unless user
  explicitly shares/exports a created artifact. No raw image content or biometric data in logs,
  analytics, crash reports or default diagnostics.
- No face identity recognition/names, no emotion inference, no sensitive-attribute inference.
- Explicit camera/microphone permission prompts at point of use (not launch), visible active
  camera indicator; permission denial leaves non-camera features usable.

## Data handling
| Data | Storage | Retention/control |
|---|---|---|
| Camera frames / preview | memory only; native buffers released on stop/background/error | never persisted unless user captures photo/video |
| Face landmarks / segmentation masks | memory only; cleared on no-face/stop | not logged/uploaded |
| Captured photos/videos | app-private creation dir; optional export to Photos/files | user delete; gallery shows local only |
| Gallery analysis (categories/embeddings) | app-private index; user-triggered cancellable job | user can clear index/delete per item; no face names |
| Model artifacts/manifests | app-private pack dir; sha256 pinned | verify before load; delete uninstalls |
| Diagnostics | numeric counters/version strings | no image content; optional export excludes pixels/biometrics |
| Download URLs/catalog | HTTPS; no user images sent | offline after install; ATS dev exception only local mock |

## Security
- Never load unverified artifacts: verify size + sha256 (+ signature when EdgeFlow M2 public API exists);
  reject unsupported format/runtime; enforce storage quota; atomic install; safe recovery of partial downloads.
- Keep package boundaries: only documented public SDK APIs; no private native symbols, no dynamic code loading.
- Model licensing: record license/attribution in manifests and Settings → Licenses; block MobileCLIP/
  unclear weights; no bundled artifact without license file.
- Permissions/entitlements minimal; no contacts/location/health; camera/mic only; photo library add
  only on explicit export; no analytics SDKs without review.
- Backgrounding/call interruption/preemption: stop camera, release pending frames/model resources,
  clear overlays; resume requires fresh permission/camera state; no stale frames after resume.
- Threat notes: untrusted model files (treat as data, validate manifest/format before load), gallery
  exports user-initiated only, local HTTP mock server dev-only (bind localhost/LAN explicitly, no
  production ATS exception), clipboard OCR text user-initiated copy.
