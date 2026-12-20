# W7 A05 — Mobile Conformance and Device Validation

**State:** `done` for contract conformance and host/emulator evidence · physical-device smoke
**unverified** (no device attached)

Verify the same public contract across Android, iOS and React Native while keeping
host, simulator/emulator and physical-device evidence in separate columns. Contract:
ADR-0011; handoff: `docs/mobile/w7-w8-handoff.md`.

## Deliverables

| Path | Role |
|---|---|
| `docs/mobile/conformance-cases.md` | C01–C16 shared lifecycle/error/handle contract cases mapped to the Kotlin, Swift and TypeScript test names |
| `scripts/check_mobile_conformance.py` | `MobileConformanceContractTest`: fails when any case's test is missing from any suite |
| `docs/mobile/support-matrix.md` | support matrix (OS, SDK, CPU arch, app architecture, runtime package, versions) with host / simulator-emulator / device columns |
| `docs/mobile/w7-w8-handoff.md` | passed / unverified / blocked lists and W8 entry checklist |

## Contract suite status (cases C01–C16)

| Suite | Command | Result |
|---|---|---|
| Host C++ boundary (`EdgeFlowMobileBoundaryTest`) | `ctest -R EdgeFlowMobileBoundaryTest` | green |
| Kotlin JVM facade (`EdgeFlowFacadeTest`) | `gradle :edgeflow:testDebugUnitTest` | **16 / 16** |
| Kotlin emulator instrumentation (`EdgeFlowInstrumentedTest`) | `gradle :edgeflow:connectedDebugAndroidTest` on Pixel_7 AVD API 37 arm64 **and** Pixel_7_2 AVD API 34 arm64 | **3 / 3** each (emulator) |
| Swift facade (`EdgeFlowFacadeTests`) + real C ABI (`EdgeFlowCAbiTests`) | `swift test` (macOS arm64 slice) | **20 / 20** (16 + 4) |
| iOS simulator runtime probe (`Probe.app`) | `bash bindings/ios/run-simulator-probe.sh` on iPhone 18 Pro simulator (iOS 27.3) | 10 checks PASS — `SIMULATOR PROBE OK` |
| TypeScript facade (`edgeflow.test.ts`) | `npm test` | **16 / 16** |
| Shared contract presence | `python3 scripts/check_mobile_conformance.py` | `16 cases present in Kotlin, Swift and TypeScript suites` |
| CTest inventory | `ctest --test-dir build` | **43 / 43**; gate `full` passed |

## Acceptance criteria

- [x] Support matrix defines OS, device tier, CPU arch, app architecture, RN/TS versions, native runtime package versions
- [x] Same lifecycle/error/handle contract cases (C01–C16) run in Kotlin, Swift and TypeScript suites, guarded by `MobileConformanceContractTest`
- [x] Host and emulator evidence recorded in separate columns from physical-device evidence
- [x] Background/foreground, low-memory path and device backend claims are **not** inferred from emulator/host runs
- [x] Logs, package hashes, OS/device versions, build versions, lifecycle results and unsupported paths handed to W8
- [ ] Minimal physical-device smoke on one Android and one iOS device — **unverified, blocked** (no hardware in this environment)
- [ ] Device backend/NPU/GPU claim from reliable evidence — **not claimed**

## Evidence summary

- Kotlin JVM 16/16 · Android emulator instrumentation 3/3 on Pixel_7 (API 37) and 3/3 on Pixel_7_2
  (API 34), both arm64-v8a
- Swift `swift test` 20/20 (macOS arm64 slice) · iOS simulator runtime probe 10/10 PASS on iPhone 18 Pro
  simulator (iOS 27.3)
- TypeScript `npm test` 16/16 · tsc strict build clean
- Core `ctest` **43 / 43** (includes `MobileAbiInventoryTest` and `MobileConformanceContractTest`)
- Public headers unchanged; 21 `ef_*` exports; no new `ef_status_t`
- Physical Android/iOS devices: **unverified** — see `docs/mobile/w7-w8-handoff.md`

**Next:** W8 — M0 Integration Gate
