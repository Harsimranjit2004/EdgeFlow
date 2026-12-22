# EdgeFlow Lens — EdgeFlow feature matrix

Live status of every EdgeFlow milestone in this app against the published
`@harsimranjit/edgeflow-sdk@2.2.0`. "Verified on device" means physical iPhone 18 Pro
(`00008160-001C7D2C2EA0000A`, iOS 27.0.1) with the signed Release build described in
`docs/evidence/ios/test-report.md`. Anything not run on the device is labelled as such.

| Milestone | Domain | What the SDK exposes in 2.2.0 | How EdgeFlow Lens uses it |
|---|---|---|---|
| M0 | Engine / predictor / run | `createEdgeFlow`, `EdgeFlowEngine` (`createEngine`, `createPredictor`), `EdgeFlowPredictor` (`inputSpec`, `outputSpec`, `warm`, `predict`, `submit`, `predictViaRun`), `EdgeFlowRun`, `EdgeFlowStatus` (0–19), `RunState` | **Camera**: package reference camera view (`EdgeFlowCameraView`) runs the bundled Face Mesh model on-device. **Discover / Create**: public M0 facade runs Face Mesh on a 192×192 still-photo crop. **Settings**: on-device inference check calls `createEngine → createPredictor → warm → predict` with a synthetic tensor. |
| M1 | Model lifecycle | C ABI only; `capabilityReport()` → `gated` | Not exposed. The Models tab implements an app-level pack store (download → size + SHA-256 verify → atomic move → uninstall) and labels it "app-verified, not EdgeFlow registry-signed". |
| M2 | Trust & signed import | C ABI only; `gated` | Not exposed. Bundled Face Mesh is a package reference artifact; the UI states it is not M1/M2 registry-verified. |
| M3 | Runtime resolution & capabilities | C ABI only; `gated` | Not exposed. Runtime is linked inside the package; the app cannot inspect capabilities. |
| M4 | Sessions & leases | C ABI only; `gated` | Not used. Camera view and per-photo analysis each own their engine/predictor handle and close it. |
| M5 | Scheduler & admission | C ABI only; `gated` | Not used. The app runs at most one inference at a time; app-side sequencing is never labelled as EdgeFlow scheduling. |
| M6 | Model-call DAG | C ABI only; `gated` | Not used. No multi-model graph claim. |
| M7 | Observability / telemetry | `liveMetrics()` snapshot for the package camera view only; no core telemetry API | **Settings** shows measured camera/infer/render FPS, infer/e2e p50/p95/p99, drops, stale, queue depth/high-water, errors, footprint, state, all read from `edgeflow.liveMetrics()`. |
| M8 | Contracts & predictor registry | C ABI only; `gated` | Not used. The photo pipeline checks the predictor's `inputSpec()` equals `[1,3,192,192]` before predicting. |
| M9 | Reliability & adaptive | C ABI only; `gated` | Not used. App-owned error copy + retry; no retry/breaker/fallback claim. |
| M10 | Streaming data plane | C ABI only; `gated` | Not used. Live frames stay inside the package's native camera view (latest-frame queue capacity 1, one in-flight); the app only reads metrics. |

## Product features that are intentionally not implemented yet

| Feature | Blocker |
|---|---|
| Hand / gesture / pose effects | No public mobile API for a generic camera→model branch; no ExecuTorch `.pte` conversion established for MediaPipe `.task` models. |
| Person segmentation, background blur/replace | Live view exposes only the Face Mesh model; no generic native camera/render hook; segmentation packs not exported yet. |
| Object detection / scene classification / visual search | Models not exported to `.pte` yet; requires the same generic camera path for live use. Even on still photos, selected packs need the app's pack store plus a task-specific tensor pipeline. |
| OCR, QR, documents, translation | Planned as platform-native (Apple Vision / ML Kit), clearly labelled — not EdgeFlow inference. |
| Object cutouts / stickers | Planned via platform subject lifting first; promptable segmentation (MobileSAM) needs license review and is not for live inference. |
| Local embeddings / similarity search | No commercially cleared embedding model chosen; MobileCLIP weights are research-only. |
| Video recording with effects | Needs native capture + encoder work; not in this phase. |
| Rear camera in live AR | The 2.2.0 package camera view is front-camera only; no public switch API. |
| Photo capture from the live preview | The package camera view exposes no snapshot API. Photos for Coach/Studio come from the system picker/camera UI. |
| Android | No Android native module in the package, no physical Android device attached. |

## Boundary correction (see phase0/15-sdk-boundary-correction.md)

The 2.2.0 package camera view and its `filterStyle` overlays are a reference convenience, not the
intended long-term SDK surface. EdgeFlow Lens keeps product code in this folder; the SDK ask for
the next release is a generic native camera/frame + predictor-branch API and moving filter
rendering into the app.
