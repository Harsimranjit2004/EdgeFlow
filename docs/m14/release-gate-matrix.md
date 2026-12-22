# M14 Release Compatibility / Acceptance Matrix

**Policy:** ADR-0028 · **Evidence:** `docs/evidence/m14/` · **Host:** macOS arm64, JDK 17, Xcode 27.3, Node 25.8.2

| # | Requirement | Host arm64 | Android physical | iOS physical | Simulator/Emulator |
|---|---|---|---|---|---|
| 1 | Surface canonical v2 audits 151 C exports | Pass | n/a | n/a | n/a |
| 2 | C ABI v1 unchanged; inventory 151/151 | Pass | n/a | n/a | n/a |
| 3 | 20 status codes parity C/TS/Kotlin/Swift | Pass | n/a | n/a | n/a |
| 4 | 11 capability rows parity; M1–M10 binding gated | Pass | Gated | Gated | Gated |
| 5 | Clean C11 consumer compile/run | Pass | n/a | n/a | n/a |
| 6 | React Native host tests 19/19 | Pass | Unverified | Unverified | Unverified |
| 7 | RN npm pack local tarball checksum | Pass | Unverified | Unverified | Unverified |
| 8 | Expo custom dev build / RN native module | Not produced | Unverified | Unverified | Unverified |
| 9 | Android Kotlin JVM unit tests | Pass | n/a | n/a | n/a |
| 10 | Android AAR packages core + JNI | Pass | n/a | n/a | n/a |
| 11 | Android arm64 core ELF 151 symbols | Pass | n/a | n/a | n/a |
| 12 | Android x86_64 core ELF 151 symbols | Pass | n/a | n/a | n/a |
| 13 | iOS xcframework 3 slices × 151 symbols | Pass | n/a | n/a | n/a |
| 14 | Swift host tests 22/22 incl. real C ABI | Pass | n/a | n/a | n/a |
| 15 | CLI validate/inspect/digest + schema v1 | Pass | n/a | n/a | n/a |
| 16 | CLI exit codes 0/3/4/5/6 + integrity/auth separation | Pass | n/a | n/a | n/a |
| 17 | Website 18 pages / 21 labeled samples / links | Pass | n/a | n/a | n/a |
| 18 | Website accessibility landmarks + contrast ≥4.5 | Pass | n/a | n/a | n/a |
| 19 | Website manual browser/screen-reader review | Unverified | n/a | n/a | n/a |
| 20 | Package manifest pins + artifact checksums | Pass | n/a | n/a | n/a |
| 21 | Registry publication (Maven/CocoaPods/npm) | Not done | n/a | n/a | n/a |
| 22 | Clean remote consumer resolution | Not done | Unverified | Unverified | Unverified |
| 23 | Core ctest 67/67 + privacy/neutral headers | Pass | n/a | n/a | n/a |
| 24 | Physical-device golden/performance/thermal | Unverified | Unverified | Unverified | Unverified |
| 25 | M1–M10 language facade methods | Gated | Gated | Gated | Gated |
| 26 | M11–M13 / zero-copy / Flutter-Unity-Python | Out of scope | Out of scope | Out of scope | Out of scope |
| 27 | Host-limited SDK v2 pilot release | **GO** | — | — | — |
| 28 | Universal mobile SDK release | **NO-GO** | Unverified | Unverified | Unverified |
