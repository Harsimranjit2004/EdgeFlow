# EdgeFlow SDK v2 reference demo package

> **Host-verified pilot reference — NOT a published package.** Package name
> `@harsimranjit2004/edgeflow-sdk-demo` is a private in-repo reference; the SDK
> dependency `@harsimranjit2004/edgeflow-sdk@2.0.0` is **not yet published**
> (license `UNLICENSED` / no repository LICENSE yet). This demo uses the local
> `file:../../bindings/react-native` dependency for host verification.

This reference package exercises **every public value/class/method** exported by
the SDK v2 facade over `@harsimranjit2004/edgeflow-sdk`:

- constants: `SDK_VERSION`, `SURFACE_VERSION`, `ABI_VERSION`, `DEFAULT_TIMEOUT_MS`, `CAPABILITY_REPORT`
- classes/errors: `EdgeFlowEngine`, `EdgeFlowPredictor`, `EdgeFlowRun`, `EdgeFlowError`, `EdgeFlowStatus`, `RunState`
- functions: `createEdgeFlow`, `statusNameFor`
- full M0 workflow: engine create/close (idempotent), missing-native-module path, closed-handle local errors, predictor create/inputSpec/outputSpec/warm/predict/submit, run poll/wait/cancel/result/close, `predictViaRun`, timeout as typed failure, async non-blocking Promise behavior
- additive status codes 0–19 canonical names and typed error mapping (`untrusted`, `timeout`, `invalid_handle`, `not_supported`, …)
- capability report: M0 verified; M1–M10 C ABI verified but language binding **gated**; missing device checks remain Unverified

`mock-native.mjs` is a deterministic host mock adapter implementing the async-only
`NativeEdgeFlowModule` contract used **only for this demo**. It is not shipped in
the SDK and is not a device runtime. `device.mjs` shows the real dev-build call
sites (`createEdgeFlow()` without a mock) which require an Expo custom development
build / React Native native module — Unverified on this host.

## Run

```bash
cd examples/sdk-demo
npm install        # installs local file: SDK and builds its dist via prepack/prepare
npm test           # node --test -> reference demo assertions
npm run demo       # prints every exercised surface call + DEMO_OK
```

After the package identity/license are approved and the SDK is published to npm,
replace the dependency with the registry version:

```json
{ "dependencies": { "@harsimranjit2004/edgeflow-sdk": "2.0.0" } }
```

## Not claimed
Physical Android/iOS device execution, Expo custom development build/native module,
M14 simulator/emulator, real ExecuTorch mobile runtime, R8/minification device
validation, manual browser/screen-reader review. M1–M10 language facade methods are
gated; zero-copy, camera/native buffers, M11–M13 and Flutter/Unity/Python targets
are out of scope.
