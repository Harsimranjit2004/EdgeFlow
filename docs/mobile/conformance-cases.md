# Mobile conformance contract cases (W7-A05)

One lifecycle/error/handle contract, exercised by all three facade suites. The
check `scripts/check_mobile_conformance.py` (CTest `MobileConformanceContractTest`)
fails when a case is missing from any suite, so the facades cannot drift apart
silently.

| Case | Contract subject | Kotlin (`EdgeFlowFacadeTest`) | Swift (`EdgeFlowFacadeTests`) | TypeScript (`edgeflow.test.ts`) |
|---|---|---|---|---|
| C01 | engine create and idempotent close releases once | `engineCloseIsIdempotentAndReleasesOnce` | `testEngineCloseIsIdempotentAndReleasesOnce` | `engine close is idempotent and releases once` |
| C02 | closed engine rejects locally without a native call | `closedEngineRejectsLocallyWithoutCallingNative` | `testClosedEngineRejectsLocallyWithoutCallingNative` | `closed engine rejects locally without calling native` |
| C03 | engine create failure maps code, status name and message | `engineCreateFailureCarriesCodeNameAndMessage` | `testEngineCreateFailureCarriesCodeNameAndMessage` | `engine create rejection maps code, statusName and message` |
| C04 | load / missing-module precheck before any native call | `loadErrorIsReportedBeforeAnyNativeCall` | `testLoadErrorIsReportedBeforeAnyNativeCall` | `missing native module reports loadError and rejects before any native call` |
| C05 | predictor spec parsed into values | `predictorSpecIsParsedIntoValues` | `testPredictorSpecIsParsedIntoValues` | `predictor spec is parsed into plain values` |
| C06 | predictor spec failure maps status | `predictorSpecFailureMapsStatus` | `testPredictorSpecFailureMapsStatus` | `predictor spec rejection maps status and message` |
| C07 | predict copies the output before release | `predictCopiesOutputIntoKotlinArray` | `testPredictCopiesOutputIntoSeparateArray` | `predict resolves with a copied Float32Array output` |
| C08 | predict failure maps status code and copied message | `predictFailureMapsStatusCodeAndCopiedMessage` | `testPredictFailureMapsStatusCodeAndCopiedMessage` | `predict rejection maps status code and message` |
| C09 | closed predictor rejects locally without a native call | `closedPredictorRejectsLocallyWithoutCallingNative` | `testClosedPredictorRejectsLocallyWithoutCallingNative` | `closed predictor rejects locally without calling native` |
| C10 | warm maps success and failure | `warmMapsSuccessAndFailure` | `testWarmMapsSuccessAndFailure` | `warm maps success and rejection` |
| C11 | submit / wait / result releases the run exactly once | `submitWaitResultReleasesRunExactlyOnce` | `testSubmitWaitResultReleasesRunExactlyOnce` | `submit, wait, result and close release the run exactly once` |
| C12 | run poll states and cancel mapping | `runPollStateAndCancelMapping` | `testRunPollStateAndCancelMapping` | `run poll states and cancel map cleanly` |
| C13 | run wait timeout is a failure, not a state | `runWaitTimeoutIsAFailureNotAState` | `testRunWaitTimeoutIsAFailureNotAState` | `run wait timeout is a rejection, not a state` |
| C14 | predictViaRun submit/wait/result/release pipeline | `predictViaRunUsesSubmitWaitResultAndReleasesRun` | `testPredictViaRunUsesSubmitWaitResultAndReleasesRun` | `predictViaRun uses submit, wait, result and releases the run` |
| C15 | worker/callback dispatch keeps blocking work off UI/JS threads | `predictAsyncRunsOffCallerThreadAndDeliversOnCallbackExecutor` | `testPredictAsyncRunsOnWorkQueueAndDeliversOnCallbackQueue` | `predict is asynchronous and does not block the JS thread` |
| C16 | async predictor failure is delivered to the caller | `createPredictorAsyncDeliversNativeFailure` | `testCreatePredictorAsyncDeliversNativeFailure` | `createPredictor rejection delivers not_found with native message` |

## Plus real-ABI checks per platform

| Suite | Real C ABI check | Result |
|---|---|---|
| Host C++ (`EdgeFlowMobileBoundaryTest`) | 21-function ABI driven with the mock executor: handle close, stale handle, NULL destroy clears error, copies valid after teardown | 42/42 ctest suite green |
| Swift (`EdgeFlowCAbiTests`, macOS slice) | version/status strings, invalid config → `INVALID_ARGUMENT`, engine lifecycle, unknown model → `NOT_FOUND`, success clears last error, closed engine local rejection | 4/4 |
| Kotlin instrumented (`EdgeFlowInstrumentedTest`, Pixel_7 AVD API 37 arm64) | library load, version/abi, invalid config → `INVALID_ARGUMENT` + message, create/close twice, unknown model → `NOT_FOUND`, closed engine local `INVALID_HANDLE` | 3/3 (emulator only; W8 adds repeated lifecycle) |
