# ADR-0017 — M0 closure with owner-approved scope exception (Android device rows deferred to M1)

**Status:** Accepted (owner scope exception)
**Date:** 2026-12-21
**Owner / approver:** Harsimranjit Singh (repository owner)
**Related:** ADR-0015 (M0 integration gate, D11 owner exception), `docs/m0/final-report.md`,
`docs/m0/gate-matrix.md`, `docs/m0/mobile-matrix.md`

## Context

ADR-0015 froze the M0/P0 integration gate and required, per the implementation plan, separate host,
Android and iOS feasibility evidence with **at least one supported physical device per mobile
platform**. At W8 close the recommendation was No-Go because no physical device was attached.

On 2026-12-21 the iOS side was completed on a physical **iPhone 18 Pro (iPhone19,2, iOS 27.0.1)**:

* G14 — real-model E2E through the RN example (`@edgeflow/react-native` → `EdgeFlowModule.mm` →
  `libedgeflow_runtime.a` + ExecuTorch 1.5.0 iOS runtime): **Pass** (presence 0.9998 on a camera
  frame; native live view **20.7 fps**, presence **1.000**, mesh aligned on the face).
* G16 — physical iOS device feasibility: **Pass** (`docs/evidence/w8/ios-device-*`).
* G17 — React Native / Expo development build: **Pass** (iOS device; Android module not written).
* G18 — mobile timing observation: **Partial** (20.7 fps measured; backend unknown).

No physical Android device is attached to this environment (`adb devices` empty), and the Android
package still embeds the standalone core, so:

* **G13** Android real-model E2E through bindings — Unverified.
* **G15** Physical Android device feasibility (mandatory) — Unverified.

## Decision

The owner approves a **scope exception for M0 closure** under ADR-0015 D11:

1. M0 is **accepted as closed (Go with scope exception)** with the evidence on record: all host
   gates G1–G9, G12 Pass; Android/iOS emulator/simulator bridge gates G10/G11 Pass; iOS real-model +
   physical device gates G14/G16/G17 Pass; G18 Partial.
2. **G13 and G15 remain Unverified** in the gate matrix and mobile matrix — they are explicitly
   **waived for M0 and deferred to M1**. They are not re-labelled Pass and no Android
   physical-device or Android real-model support claim may be made from M0 evidence.
3. M1 work may start. Before any Android support claim (or Android release gate), M1 must deliver:
   the Android ExecuTorch mobile runtime linked into the Android binding/sample (or example app),
   the Android native module/camera view if claimed, and a physical Android device run archived as
   evidence closing G13 and G15.

## Consequences

* M0 curriculum/roadmap status becomes closed (Go with scope exception); `AGENTS.md` position
  updated to allow M1 work.
* Risk recorded: M0 has no physical Android evidence; Android lifecycle/bridge evidence is
  emulator-only (API 37 and API 34 arm64-v8a AVDs) and the Android package returns `NOT_FOUND` for
  model creation until the ExecuTorch runtime is integrated.
* G18 remains Partial (device backend unknown, no memory/thermal metrics); no claim of universal
  device support.
* Reversal: if the owner attaches an Android device, G13/G15 can be closed by evidence later; this
  ADR would then be superseded by an addendum recording the device evidence.

## Addendum (2026-12-22): G13/G15 remain Unverified after M1/M2

M1 (ADR-0018) and the M2 host/core slice (ADR-0019) are merged to `main`. No physical Android device
was attached during M1 or M2, so G13 (Android real-model E2E) and G15 (physical Android device
feasibility) remain **Unverified**; the M1 deferral did not close them. The owner exception continues:
they must be closed by Android device evidence before any Android support claim, carried forward to
M3 or the next hardware-available opportunity. No Android device or Android trust-lane claim is made.
