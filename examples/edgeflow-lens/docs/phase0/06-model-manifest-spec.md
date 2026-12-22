# 6. Model & Effect-Pack Manifest Specification

Versioned JSON metadata served by optional catalog/artifact service and cached locally. App verifies
manifest signature when trust infra exists; otherwise pins sha256 and labels pack as app-verified,
not M1/M2 registry-verified. Never load an artifact whose sha256/size/format/runtime requirement fails.

## Model manifest fields (required)
| Field | Type | Description |
|---|---|---|
| `schemaVersion` | string | e.g. `edgeflow.pack.v1` |
| `modelId` | string | reverse-DNS/stable id, e.g. `org.edgeflow.facemesh` |
| `version` | semver | immutable artifact version |
| `displayName` | string | user-facing store title |
| `description` | string | short product copy |
| `task` | enum | `face_landmarks` \| `person_segmentation` \| `object_detection` \| `scene_classification` \| `hand_landmarks` \| `pose_landmarks` \| `depth` \| `embedding` \| `other` |
| `inputContract` | object | `{ dtype, shape, layout, colorOrder, normalization, dimensions:[w,h], notes }` |
| `outputContract` | object | `{ dtype, shape, layout, classes?, landmarks?, notes }` |
| `format` | string | `executorch.pte` (only supported runtime format today); reject others at install |
| `quantization` | string | `float32` \| `float16` \| `int8` \| `none` |
| `inputWidth`,`inputHeight` | ints | pixel dimensions |
| `artifactSize` | int | bytes; must match download `Content-Length` and local file |
| `sha256` | string | lowercase hex digest of artifact; verified before install/load |
| `downloadUrl` | string | HTTPS URL (or local mock URL for dev); can be relative to catalog |
| `license` | object | `{ spdx, name, attribution, licenseUrl, redistributable }` |
| `runtimeRequirements` | object | `{ minSdkVersion, minCAbi, runtime:"executortch-1.5.0", requiredSymbols?, supportedBackends:["cpu"] }` |
| `backendCompatibility` | string[] | e.g. `["cpu"]`; only advertise after device benchmark |
| `minDevice` | object | `{ platform:"ios", minOs:"17.0", minModel? , memoryMB? }` or android equivalent |
| `dependencies` | array | modelIds/versions required; empty if standalone |
| `compatibility` | object | `{ appVersionRange, edgeflowVersionRange, notes }` |
| `effectPackId` | string? | optional link to visual effect manifest |
| `previewAsset` | string? | remote/asset id for store card (no user data) |
| `createdAt`/`updatedAt` | ISO date | catalog metadata |

## Effect-pack manifest
`{ schemaVersion, effectPackId, name, description, modelDependencies:[{modelId,version}], overlays:[...], blendModes, intensityRange, renderer:"native-arkit?/skia/gl", attribution, license, previewAsset, compatibility }`
Filters may be pure renderer assets (glasses/hats) with no model; they must still reference FaceMesh dependency.

## Download/install state machine
`available → downloading(bytes, etag/resume) → downloaded(temp) → verified(sha256+size) → installed(atomic rename, manifest saved) → active`
Failures: `hash_mismatch`, `size_mismatch`, `unsupported_format`, `incompatible_runtime`, `disk_full`, `network_interrupted`, `cancelled`. Recover interrupted downloads via partial file + range/ETag when supported; retry resumes or restarts safely; never install partial file. Uninstall removes artifact + manifest + derived preview; active model fallback uses last-known-good pack or bundled FaceMesh.

## Store UI rules
Show license/attribution, size, version, task, compatibility, installed/update state; hide internal runtime jargon outside Settings → Diagnostics. Verify digest on every install/update before exposing availability; offline after install; storage manager shows per-pack bytes and total quota (proposed default 1.5 GB with LRU eviction prompt, no silent deletion of user creations).
