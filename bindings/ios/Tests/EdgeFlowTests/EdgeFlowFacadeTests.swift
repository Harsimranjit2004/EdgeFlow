import XCTest
@testable import EdgeFlow

/// Scripted bridge: exercises the Swift facade's wrapper lifecycle, status
/// mapping and queue dispatch without touching the C ABI.
private final class FakeBridge: EdgeFlowNativeBridge {
    var loadErrorValue: String?
    var lastError = ""
    var engineStatus: Int32 = 0
    var predictorStatus: Int32 = 0
    var warmStatus: Int32 = 0
    var specStatus: Int32 = 0
    var predictStatus: Int32 = 0
    var submitStatus: Int32 = 0
    var pollStatus: Int32 = 0
    var pollState: Int32 = RunState.running.rawValue
    var waitStatus: Int32 = 0
    var cancelStatus: Int32 = 0
    var resultStatus: Int32 = 0
    var specValues: [Int64] = [0, 1, 1, 2, 0, 0, 0, 0, 0, 0, 0, 8]
    var outputSpecValues: [Int64] = [0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 4]
    var prediction: Float = 3.75

    var engineCalls = 0
    var predictorCalls = 0
    var predictCalls = 0
    var submitCalls = 0
    var resultCalls = 0
    var destroyedEngines: [OpaquePointer] = []
    var destroyedPredictors: [OpaquePointer] = []
    var releasedRuns: [OpaquePointer] = []
    var predictQueueTag: String?

    func loadError() -> String? { loadErrorValue }
    func abiVersion() -> UInt32 { 1 }
    func version() -> String { "0.1.0-dev" }
    func statusString(_ status: Int32) -> String {
        switch status {
        case 0: return "ok"
        case 1: return "invalid_argument"
        case 2: return "invalid_handle"
        case 4: return "not_found"
        case 5: return "not_supported"
        case 6: return "invalid_state"
        case 9: return "timeout"
        case 10: return "runtime_error"
        case 11: return "internal_error"
        default: return "status_\(status)"
        }
    }
    func lastErrorMessage() -> String { lastError }

    func createEngine(
        maxSessions: UInt32,
        storageRoot: String,
        outStatus: UnsafeMutablePointer<Int32>
    ) -> OpaquePointer? {
        engineCalls += 1
        outStatus.pointee = engineStatus
        return engineStatus == 0 ? OpaquePointer(bitPattern: 0x100) : nil
    }

    func destroyEngine(_ handle: OpaquePointer) { destroyedEngines.append(handle) }

    func createPredictor(
        engine: OpaquePointer,
        modelName: String,
        outStatus: UnsafeMutablePointer<Int32>
    ) -> OpaquePointer? {
        predictorCalls += 1
        outStatus.pointee = predictorStatus
        return predictorStatus == 0 ? OpaquePointer(bitPattern: 0x200) : nil
    }

    func warmPredictor(_ handle: OpaquePointer) -> Int32 { warmStatus }

    func predictorSpec(_ handle: OpaquePointer, isInput: Bool) -> [Int64] {
        var values = isInput ? specValues : outputSpecValues
        values[0] = specStatus <= 0 ? 0 : Int64(specStatus)
        return values
    }

    func predict(_ handle: OpaquePointer, input: [Float], outputElements: Int) -> (status: Int32, output: [Float]) {
        predictCalls += 1
        if let key = dispatchKey { predictQueueTag = DispatchQueue.getSpecific(key: key) }
        if predictStatus != 0 { return (predictStatus, []) }
        var output = [Float](repeating: 0, count: outputElements)
        if outputElements > 0 { output[0] = prediction }
        return (0, output)
    }

    var dispatchKey: DispatchSpecificKey<String>?

    func destroyPredictor(_ handle: OpaquePointer) { destroyedPredictors.append(handle) }

    func submit(
        _ handle: OpaquePointer,
        input: [Float],
        outStatus: UnsafeMutablePointer<Int32>
    ) -> OpaquePointer? {
        submitCalls += 1
        if let key = dispatchKey { predictQueueTag = DispatchQueue.getSpecific(key: key) }
        outStatus.pointee = submitStatus
        return submitStatus == 0 ? OpaquePointer(bitPattern: 0x300) : nil
    }

    func pollRun(_ handle: OpaquePointer, outState: UnsafeMutablePointer<Int32>) -> Int32 {
        outState.pointee = pollState
        return pollStatus
    }

    func waitRun(_ handle: OpaquePointer, timeoutMs: UInt32) -> Int32 { waitStatus }
    func cancelRun(_ handle: OpaquePointer) -> Int32 { cancelStatus }

    func runResult(_ handle: OpaquePointer, outputElements: Int) -> (status: Int32, output: [Float]) {
        resultCalls += 1
        if resultStatus != 0 { return (resultStatus, []) }
        var output = [Float](repeating: 0, count: outputElements)
        if outputElements > 0 { output[0] = prediction }
        return (0, output)
    }

    func releaseRun(_ handle: OpaquePointer) { releasedRuns.append(handle) }
}

private func makeEngine(_ bridge: FakeBridge, file: StaticString = #filePath, line: UInt = #line) -> EdgeFlowEngine {
    let result = EdgeFlowEngine.create(using: bridge, maxSessions: 4, storageRoot: "test-root")
    guard case let .success(engine) = result else {
        XCTFail("engine create failed: \(result)", file: file, line: line)
        fatalError()
    }
    return engine
}

private func makePredictor(_ bridge: FakeBridge, file: StaticString = #filePath, line: UInt = #line) -> EdgeFlowPredictor {
    let result = makeEngine(bridge, file: file, line: line).createPredictor(modelName: "mock")
    guard case let .success(predictor) = result else {
        XCTFail("predictor create failed: \(result)", file: file, line: line)
        fatalError()
    }
    return predictor
}

final class EdgeFlowFacadeTests: XCTestCase {
    func testEngineCloseIsIdempotentAndReleasesOnce() {
        let bridge = FakeBridge()
        let engine = makeEngine(bridge)
        XCTAssertTrue(bridge.destroyedEngines.isEmpty)

        engine.close()
        engine.close()
        XCTAssertTrue(engine.isClosed)
        XCTAssertEqual(bridge.destroyedEngines, [OpaquePointer(bitPattern: 0x100)!])
    }

    func testClosedEngineRejectsLocallyWithoutCallingNative() {
        let bridge = FakeBridge()
        let engine = makeEngine(bridge)
        engine.close()

        let result = engine.createPredictor(modelName: "mock")
        guard case let .failure(error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.invalidHandle)
        XCTAssertEqual(error.statusName, "invalid_handle")
        XCTAssertEqual(error.message, "engine is closed")
        XCTAssertEqual(bridge.predictorCalls, 0)
    }

    func testEngineCreateFailureCarriesCodeNameAndMessage() {
        let bridge = FakeBridge()
        bridge.engineStatus = EdgeFlowStatus.invalidArgument
        bridge.lastError = "max_sessions must be greater than zero"

        let result = EdgeFlowEngine.create(using: bridge, maxSessions: 0, storageRoot: "x")
        guard case let .failure(error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.invalidArgument)
        XCTAssertEqual(error.statusName, "invalid_argument")
        XCTAssertEqual(error.message, "max_sessions must be greater than zero")
        XCTAssertEqual(bridge.engineCalls, 1)
    }

    func testLoadErrorIsReportedBeforeAnyNativeCall() {
        let bridge = FakeBridge()
        bridge.loadErrorValue = "missing framework slice arm64-simulator"
        let result = EdgeFlowEngine.create(using: bridge, maxSessions: 4, storageRoot: "x")
        guard case let .failure(error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.notSupported)
        XCTAssertTrue(error.message.contains("missing framework slice"))
        XCTAssertEqual(bridge.engineCalls, 0)
    }

    func testPredictorSpecIsParsedIntoValues() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        guard case let .success(spec) = predictor.inputSpec else { return XCTFail("spec failed") }
        XCTAssertEqual(spec.dtype, 1)
        XCTAssertEqual(spec.rank, 1)
        XCTAssertEqual(spec.shape, [2, 0, 0, 0, 0, 0, 0, 0])
        XCTAssertEqual(spec.dataSize, 8)
        XCTAssertEqual(spec.elementCount, 2)
    }

    func testPredictorSpecFailureMapsStatus() {
        let bridge = FakeBridge()
        bridge.specStatus = EdgeFlowStatus.invalidHandle
        bridge.lastError = "stale predictor handle"
        let predictor = makePredictor(bridge)
        guard case let .failure(error) = predictor.outputSpec else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.invalidHandle)
        XCTAssertEqual(error.message, "stale predictor handle")
    }

    func testPredictCopiesOutputIntoSeparateArray() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        guard case let .success(output) = predictor.predict(input: [1.0, 2.0]) else {
            return XCTFail("predict failed")
        }
        XCTAssertEqual(output, [3.75])
        XCTAssertEqual(bridge.predictCalls, 1)
    }

    func testPredictFailureMapsStatusCodeAndCopiedMessage() {
        let bridge = FakeBridge()
        bridge.predictStatus = EdgeFlowStatus.runtimeError
        bridge.lastError = "executor returned no output"
        let predictor = makePredictor(bridge)
        guard case let .failure(error) = predictor.predict(input: [0.0, 0.0]) else {
            return XCTFail("expected failure")
        }
        XCTAssertEqual(error.status, EdgeFlowStatus.runtimeError)
        XCTAssertEqual(error.statusName, "runtime_error")
        XCTAssertEqual(error.message, "executor returned no output")
    }

    func testClosedPredictorRejectsLocallyWithoutCallingNative() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        predictor.close()
        predictor.close()

        let result = predictor.predict(input: [0.0, 0.0])
        guard case let .failure(error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.invalidHandle)
        XCTAssertEqual(error.message, "predictor is closed")
        XCTAssertEqual(bridge.predictCalls, 0)
        XCTAssertEqual(bridge.destroyedPredictors, [OpaquePointer(bitPattern: 0x200)!])
    }

    func testWarmMapsSuccessAndFailure() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        guard case .success = predictor.warm() else { return XCTFail("warm should succeed") }

        bridge.warmStatus = EdgeFlowStatus.invalidState
        bridge.lastError = "predictor is not loaded"
        guard case let .failure(error) = predictor.warm() else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.invalidState)
        XCTAssertEqual(error.message, "predictor is not loaded")
    }

    func testSubmitWaitResultReleasesRunExactlyOnce() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        guard case let .success(run) = predictor.submit(input: [1.0, 2.0]) else {
            return XCTFail("submit failed")
        }
        guard case .success = run.wait(timeoutMs: 1000) else { return XCTFail("wait failed") }
        guard case let .success(result) = run.result() else { return XCTFail("result failed") }
        XCTAssertEqual(result, [3.75])
        XCTAssertEqual(bridge.resultCalls, 1)

        run.close()
        run.close()
        XCTAssertEqual(bridge.releasedRuns, [OpaquePointer(bitPattern: 0x300)!])

        guard case let .failure(error) = run.result() else { return XCTFail("expected failure") }
        XCTAssertEqual(error.message, "run is closed")
        XCTAssertEqual(bridge.resultCalls, 1)
    }

    func testRunPollStateAndCancelMapping() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        guard case let .success(run) = predictor.submit(input: [0.0, 0.0]) else {
            return XCTFail("submit failed")
        }
        bridge.pollState = RunState.queued.rawValue
        guard case let .success(queued) = run.poll() else { return XCTFail("poll failed") }
        XCTAssertEqual(queued, .queued)
        guard case .success = run.cancel() else { return XCTFail("cancel failed") }
        bridge.pollState = RunState.cancelled.rawValue
        guard case let .success(cancelled) = run.poll() else { return XCTFail("poll failed") }
        XCTAssertEqual(cancelled, .cancelled)
        run.close()
    }

    func testRunWaitTimeoutIsAFailureNotAState() {
        let bridge = FakeBridge()
        bridge.waitStatus = EdgeFlowStatus.timeout
        bridge.lastError = "wait timed out"
        let predictor = makePredictor(bridge)
        guard case let .success(run) = predictor.submit(input: [0.0, 0.0]) else {
            return XCTFail("submit failed")
        }
        guard case let .failure(error) = run.wait(timeoutMs: 0) else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.timeout)
        XCTAssertEqual(error.message, "wait timed out")
        run.close()
    }

    func testPredictViaRunUsesSubmitWaitResultAndReleasesRun() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        guard case let .success(output) = predictor.predictViaRun(input: [1.0, 2.0], timeoutMs: 500) else {
            return XCTFail("predictViaRun failed")
        }
        XCTAssertEqual(output, [3.75])
        XCTAssertEqual(bridge.submitCalls, 1)
        XCTAssertEqual(bridge.resultCalls, 1)
        XCTAssertEqual(bridge.releasedRuns, [OpaquePointer(bitPattern: 0x300)!])
    }

    func testPredictAsyncRunsOnWorkQueueAndDeliversOnCallbackQueue() {
        let bridge = FakeBridge()
        let predictor = makePredictor(bridge)
        let workerKey = DispatchSpecificKey<String>()
        let callbackKey = DispatchSpecificKey<String>()
        let workQueue = DispatchQueue(label: "ef.worker")
        workQueue.setSpecific(key: workerKey, value: "ef.worker")
        let callbackQueue = DispatchQueue(label: "ef.callback")
        callbackQueue.setSpecific(key: callbackKey, value: "ef.callback")
        bridge.dispatchKey = workerKey

        let expectation = expectation(description: "predictAsync completion")
        var delivered: EdgeFlowResult<[Float]>?
        var callbackTag: String?
        predictor.predictAsync(
            input: [1.0, 2.0],
            workQueue: workQueue,
            completionQueue: callbackQueue
        ) { result in
            delivered = result
            callbackTag = DispatchQueue.getSpecific(key: callbackKey)
            expectation.fulfill()
        }
        wait(for: [expectation], timeout: 5)

        guard case let .success(output)? = delivered else { return XCTFail("expected success") }
        XCTAssertEqual(output, [3.75])
        XCTAssertEqual(bridge.predictQueueTag, "ef.worker")
        XCTAssertEqual(callbackTag, "ef.callback")
    }

    func testCreatePredictorAsyncDeliversNativeFailure() {
        let bridge = FakeBridge()
        let engine = makeEngine(bridge)
        bridge.predictorStatus = EdgeFlowStatus.notFound
        bridge.lastError = "no executor registered under that name"
        let workQueue = DispatchQueue(label: "ef.worker")
        let callbackQueue = DispatchQueue(label: "ef.callback")

        let expectation = expectation(description: "createPredictorAsync completion")
        var delivered: EdgeFlowResult<EdgeFlowPredictor>?
        engine.createPredictorAsync(
            modelName: "missing",
            workQueue: workQueue,
            completionQueue: callbackQueue
        ) { result in
            delivered = result
            expectation.fulfill()
        }
        wait(for: [expectation], timeout: 5)

        guard case let .failure(error)? = delivered else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.notFound)
        XCTAssertEqual(error.message, "no executor registered under that name")
    }
}
