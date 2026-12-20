# W7 — Mobile Device Integration

**State:** `in progress` · **Milestone:** M0 · **Assignments:** A01–A05

W7 brings the frozen C ABI to Android, iOS and React Native through thin facades: opaque handles owned
by closeable wrappers, copied inputs/outputs, blocking work off UI/JS threads, typed error mapping and a
fixed shutdown order. Business/runtime policy stays in the shared core; bindings only translate values
and platform lifetimes. Host/emulator evidence never counts as physical-device validation.

> Provenance: the five assignments are this repository's proposed sequencing of the workshop; W7 is not
> an upstream canonical catalogue. Contract: ADR-0011 (A01).

| # | Assignment | Subject | State |
|---|---|---|---|
| A01 | [Cross-Platform Boundary and Lifecycle](A01-boundary-and-lifecycle.md) | ADR-0011: 21-function ABI inventory, handle/output ownership, threads, error mapping, shutdown; ABI inventory + host boundary tests | `done` |
| A02 | Android Native Integration | Kotlin/JNI facade, packaging, threads, emulator/device columns | next |
| A03 | iOS Native Integration | Swift facade + C/ObjC bridge, framework layout, simulator/device columns | planned |
| A04 | React Native and Expo Facade | Typed TS facade, async promises, teardown, dev builds | planned |
| A05 | Mobile Conformance and Device Validation | Shared contract suite, emulator vs physical device evidence, W8 handoff | planned |

## Files (A01)

| Path | Role |
|---|---|
| `docs/decisions/ADR-0011-mobile-boundary-contract.md` | the boundary contract |
| `docs/mobile/abi-inventory.txt` | the 21 approved `ef_*` functions |
| `scripts/check_public_abi.py` | `MobileAbiInventoryTest`: inventory ↔ `EF_API` headers drift guard |
| `tests/unit/test_mobile_boundary.cpp` | `EdgeFlowMobileBoundaryTest`: host lifecycle contract on the C ABI with the mock executor |
| `bindings/{android,ios,react-native}/` | empty placeholders until A02–A04 |

## Evidence (A01, verified 2026-12-20)

- `ctest --test-dir build` → **42 / 42**; gate `full` passed (inventory 42)
- `EdgeFlowMobileBoundaryTest`: `Mobile boundary contract test passed: handles closed once, outputs copied, errors mapped, stale handles rejected`
- `MobileAbiInventoryTest`: `Public ABI inventory OK: 21 approved functions match the headers`
- Standalone core build → **31 / 31** (`gate standalone` passed)
- `libedgeflow.dylib` 21 `ef_*` exports unchanged; `core/include/edgeflow/` untouched
- Toolchain on this host: Xcode 27.3, Swift 6.4.4, Java present, Android SDK at `~/Library/Android/sdk`
  (`ANDROID_HOME` unset); no physical Android/iOS device attached → device column **unverified**

## Exit criteria (W7 overall)

- [ ] Each facade calls only the 21 approved C functions; inventory test stays green
- [ ] Handles have explicit ownership and exactly-once release across language wrappers
- [ ] Blocking work stays off UI/JS threads; completion delivery mechanism recorded per platform
- [ ] Errors map consistently (status code + copied message)
- [ ] Native packages build for selected architectures / versions pinned per platform
- [ ] Emulator/simulator and physical-device evidence kept in separate columns; device smoke on
      selected Android and iOS hardware before any device claim
- [ ] Remaining unsupported/unverified combinations listed and handed to W8
