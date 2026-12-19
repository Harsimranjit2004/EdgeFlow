# package-architecture.md — artifacts, their contents, and who pays for what

Status: **PROPOSED**. Packaging shapes are modelled on documented shipping practice (ExecuTorch's
CMake + AAR + XCFramework + SwiftPM layout, prefab-in-AAR for C/C++ consumers) and adapted to EdgeFlow's
C-ABI core. No size figure in this document is measured.

---

## 1. Artifact graph

```
                      ┌───────────────────────────────┐
                      │ edgeflow_core  (C++17 static) │  prefab pkg / CMake target / xcframework slice
                      │  + ef_* C ABI shim            │
                      └───────┬───────────┬───────────┘
        ┌─────────────────────┘           └──────────────────────┐
┌───────▼─────────┐   ┌───────────────────┐   ┌──────────────────▼─────────┐
│ runtime packs   │   │ android AAR       │   │ apple XCFramework          │
│ (optional, 1..n)│   │ (prefab + JNI)    │   │ + SwiftPM binaryTarget     │
│ executorch      │   └─────────┬─────────┘   └──────────────┬─────────────┘
│ onnxruntime     │             │                            │
│ litert          │   ┌─────────▼─────────┐   ┌──────────────▼─────────────┐
│ coreml (apple)  │   │ @edgeflow/rn      │   │ edgeflow_flutter plugin    │
└─────────────────┘   │ (podspec+gradle)  │   │ (CMake + podspec + ffi)    │
                      └───────────────────┘   └────────────────────────────┘
```

**Rule 1 — the core is one artifact, the runtimes are many.** The core has no compile-time dependency on any
inference engine; adapters are separate shared/static libraries discovered at runtime through the
`RuntimeAdapter` registry (Module 02). This is what keeps "an app using only ExecuTorch" from paying for
ONNX Runtime glue, and it is the packaging analogue of ExecuTorch's "only the XNNPACK and CoreML backends are
built by default" flag model (building-from-source, 200).

**Rule 2 — no artifact contains another platform's code.** `edgeflow_core` is compiled per target
(android-{arm64-v8a, x86_64}, ios-{arm64,sim-arm64}, macos-{arm64,x86_64}); SwiftPM `binaryTarget` and
Android ABI splits are the mechanisms, both documented by the platforms/ExecuTorch.

## 2. Artifact contents

| Artifact | Contains | Does NOT contain | Consumer |
|---|---|---|---|
| `libedgeflow_core.a` / `.so` | registry, artifact store, scheduler, resource governor, pipeline, session/predictor lifecycle, C ABI shim | any runtime engine, any UI, any platform `#ifdef` beyond `_WIN32`/pointer width | every binding |
| `edgeflow_core` prefab package | `include/edgeflow/*.h` (C only), `libs/android.<abi>/libedgeflow_core.so`, `prefab.json` | C++ headers | Android CMake consumers |
| `edgeflow-android.aar` | prefab package + JNI shim `.so` + Kotlin facade (`.class`) + ProGuard rules | runtime packs | Gradle/maven consumers |
| `EdgeFlow.xcframework` | `ios-arm64`, `ios-arm64_x86_64-simulator` slices of core + ObjC++ shim; `module.modulemap` exposing only C | Swift-imported C++ headers (none exist publicly) | SwiftPM / CocoaPods |
| `edgeflow-runtime-<name>` (prefab pkg / SwiftPM product / Gradle variant) | adapter + engine binary for one backend | core (declares a dependency on it) | apps that need that backend |
| `@edgeflow/react-native` (npm) | `NativeEdgeFlow.ts` Codegen spec, C++ TurboModule `.cpp/.h`, `podspec`, `android/build.gradle` that adds the core via `externalNativeBuild`, TS facade | a copy of the core | RN apps |
| `edgeflow_flutter` (pub) | `CMakeLists.txt` (Android), `edgeflow_flutter.podspec` (iOS), `ffigen` bindings, Dart wrapper | a copy of the core | Flutter apps |

## 3. Build system: one generator, four consumers

- **CMake ≥ 3.24 is the only build description.** Android: AGP `externalNativeBuild` runs it per ABI
  (the mechanism RN's own C++ module guide uses, 200). iOS: CMake emits the XCFramework via
  `-G Xcode` + `install` rules, or `xcodebuild -create-xcframework` over per-slice builds.
  Host: plain `cmake -B build && cmake --build build` for CI and the simulator host (`PROTOTYPE_SPEC.md`).
- **Prefab is a packaging layer, not a build system**: "Prefab is a tool for generating build system
  integrations for prebuilt C/C++ libraries … commonly distributed within an AAR via Maven"
  (google.github.io/prefab, 200). AGP ≥ 4.0 imports C/C++ dependencies from AARs
  (developer.android.com/build/native-dependencies, 200).
- **RN's Codegen is a *binding* generator, not a build generator**: specs named `Native*.ts` with a
  `codegenConfig` produce the `*CxxSpec` base class the TurboModule derives from (pure-cxx-modules, 200).
  It runs in the app's build, so the RN package must be buildable from source in the consumer app.
- **SwiftPM**: two options — (a) `binaryTarget` with a checksummed XCFramework zip (binary distribution),
  (b) source package that builds the core with CMake through a plugin (source distribution). ExecuTorch
  ships (a): "the prebuilt ExecuTorch runtime … available as a Swift PM package", pinned by branch
  `swiftpm-<version>` (using-executorch-ios, 200).

## 4. ABI stability policy

| Surface | Guarantee | Mechanism |
|---|---|---|
| `ef_*` C ABI | **stable across minor versions** | `ef_abi_version()` + per-struct `struct_size`/`struct_version`; additive only; removals require a major bump and a new soname |
| Kotlin/Java facade | source-compatible within major | facade is a thin wrapper; deprecations kept for one major |
| Swift API | source-compatible within major | `@available(*, deprecated, renamed:)` shims |
| TS/Dart APIs | semver, per package | types generated from the C header where possible |
| C++ headers (internal) | **no guarantee** — never installed publicly | `-fvisibility=hidden`; only `edgeflow/*.h` C headers ship |
| Runtime adapter SPI | versioned separately (`EF_ADAPTER_SPI 3`) | adapter declares SPI version; core refuses mismatched adapters with `EF_ERR_ADAPTER_VERSION` |

Rationale for hiding C++ entirely: Swift↔C++ interop is a compile-time type-system bridge tied to the
toolchain/libc++ used to build the core (swift.org/documentation/cxx-interop, 200), and Android's NDK
guarantees stability for the **C** platform surface, not for a C++ standard library ABI. A C++ public surface
would make every consumer build coupled to our compiler.

## 5. Binary-size control (technique, not numbers)

1. No exceptions/RTTI in the shim; core uses `ef_status` (see `platform-integration.md` §3).
2. `-Os -flto -fvisibility=hidden -ffunction-sections -fdata-sections` + `--gc-sections` (or
   `-Wl,-dead_strip` on Apple).
3. Per-backend artifacts (Rule 1) — the single largest lever.
4. Strip debug info in release; keep symbols in a separate `.dSYM`/mapping artifact (Module 12 uses it).
5. Android: `android:extractNativeLibs="false"`-style uncompressed packaging also serves `mmap` of model
   artifacts (Module 08 RM09) — one decision, two benefits.
6. Optional "lite" build profile: registry + store + scheduler only, no pipeline engine (for apps that only
   need model distribution).

## 6. Consumer matrix (who builds what)

| Consumer | Builds core? | Gets binary? | Extra work |
|---|---|---|---|
| Native Android (Kotlin) | no | AAR from Maven | add `edgeflow-runtime-*` for the backend used |
| Native Android (C++, NDK) | no | prefab package | `find_package(edgeflow)` |
| Native iOS (Swift) | no | XCFramework / SwiftPM | link the runtime product |
| React Native | **yes** (Codegen + CMake in-app) | npm package source | Gradle/`pod install`; app binary grows by the core |
| Flutter | no (plugin ships prebuilt) | pub plugin with prebuilt per-ABI libs | none |

The RN row is the one asymmetry worth naming: RN's documented C++ integration path is a source build inside
the app (`externalNativeBuild` + Codegen), so RN consumers compile the core. This is exactly what
react-native-executorch does (it ships as a library whose native part is built by the app's Gradle/Xcode).

## 7. Open questions

1. Can a single AAR expose **two** prefab packages (core + runtime pack), or must runtime packs be separate
   AARs? Prefab docs describe packaging per AAR; unverified.
2. Does SwiftPM `binaryTarget` accept an XCFramework containing a static library with C-only headers for
   App Store submission without additional privacy-manifest work? (Requires Xcode; untestable here.)
3. Gradle variant-aware selection of runtime packs (per-ABI, per-backend) needs a small AGP plugin; scope
   unknown until a real build is attempted.
