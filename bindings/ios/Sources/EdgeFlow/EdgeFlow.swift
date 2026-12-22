// W7-A03 — Swift facade over the public EdgeFlow C ABI (ADR-0011, ADR-0013).
//
// Thin transport: opaque handles are owned by closeable wrappers, inputs are
// copied for the call, outputs are copied into Swift arrays before the native
// buffer is released, and blocking work runs on caller-supplied DispatchQueues
// (no hidden scheduler, no policy in the facade).
import Foundation
import CEdgeFlow

public enum EdgeFlowStatus {
    public static let ok: Int32 = 0
    public static let invalidArgument: Int32 = 1
    public static let invalidHandle: Int32 = 2
    public static let outOfMemory: Int32 = 3
    public static let notFound: Int32 = 4
    public static let notSupported: Int32 = 5
    public static let invalidState: Int32 = 6
    public static let resourceExhausted: Int32 = 7
    public static let cancelled: Int32 = 8
    public static let timeout: Int32 = 9
    public static let runtimeError: Int32 = 10
    public static let internalError: Int32 = 11
    public static let conflict: Int32 = 12
    public static let pinned: Int32 = 13
    public static let integrity: Int32 = 14
    public static let stale: Int32 = 15
    public static let quota: Int32 = 16
    public static let untrusted: Int32 = 17
    public static let archiveRejected: Int32 = 18
    public static let busy: Int32 = 19
}

/// M14-A01 canonical SDK surface v2 (separate from C ABI v1 and native runtime version).
public let EDGEFLOW_SDK_VERSION = "2.0.0"
public let EDGEFLOW_SURFACE_VERSION = "edgeflow.sdk.surface.v2"
public let EDGEFLOW_ABI_VERSION_NUMBER: UInt32 = 1

public struct SdkInfo: Equatable {
    public let sdkVersion: String
    public let abiVersion: UInt32
    public let surfaceVersion: String
}

public struct SdkCapability: Equatable {
    public let domain: String
    public let milestone: String
    public let status: String
    public let cAbi: String
    public let binding: String
    public let note: String
}

public enum EdgeFlowSdk {
    public static let sdkVersion = EDGEFLOW_SDK_VERSION
    public static let surfaceVersion = EDGEFLOW_SURFACE_VERSION
    public static let sdkInfo = SdkInfo(
        sdkVersion: EDGEFLOW_SDK_VERSION,
        abiVersion: EDGEFLOW_ABI_VERSION_NUMBER,
        surfaceVersion: EDGEFLOW_SURFACE_VERSION
    )
    /// Canonical capability matrix: M0 is exposed in facade v2; M1–M10 C ABI is
    /// shipped but language binding exposure is gated pending device evidence.
    public static let capabilityReport: [SdkCapability] = [
        SdkCapability(domain: "core", milestone: "M0", status: "verified", cAbi: "verified", binding: "verified", note: "Curated engine/predictor/run/buffer workflow."),
        SdkCapability(domain: "models", milestone: "M1", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "trust", milestone: "M2", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "runtime", milestone: "M3", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "sessions", milestone: "M4", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "scheduler", milestone: "M5", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "pipeline", milestone: "M6", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "telemetry", milestone: "M7", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "contracts_predictor", milestone: "M8", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "reliability", milestone: "M9", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
        SdkCapability(domain: "streaming", milestone: "M10", status: "gated", cAbi: "verified", binding: "gated", note: "Native C ABI shipped; language facade deferred."),
    ]
}

public struct EdgeFlowError: Error, Equatable, LocalizedError {
    public let status: Int32
    public let statusName: String
    public let message: String

    public var errorDescription: String? { "\(statusName): \(message)" }
}

public enum EdgeFlowResult<T> {
    case success(T)
    case failure(EdgeFlowError)

    public var value: T? {
        if case let .success(value) = self { return value }
        return nil
    }

    public var error: EdgeFlowError? {
        if case let .failure(error) = self { return error }
        return nil
    }
}

public struct TensorSpec: Equatable {
    public let dtype: Int32
    public let rank: Int32
    public let shape: [Int64]
    public let dataSize: Int

    public var elementCount: Int { dataSize / MemoryLayout<Float>.size }
}

public enum RunState: Int32 {
    case queued = 0
    case running = 1
    case completed = 2
    case failed = 3
    case cancelled = 4
}

/// Internal bridge to the C ABI; tests substitute a fake implementation.
internal protocol EdgeFlowNativeBridge: AnyObject {
    func loadError() -> String?
    func abiVersion() -> UInt32
    func version() -> String
    func statusString(_ status: Int32) -> String
    func lastErrorMessage() -> String
    func createEngine(maxSessions: UInt32, storageRoot: String, outStatus: UnsafeMutablePointer<Int32>) -> OpaquePointer?
    func destroyEngine(_ handle: OpaquePointer)
    func createPredictor(engine: OpaquePointer, modelName: String, outStatus: UnsafeMutablePointer<Int32>) -> OpaquePointer?
    func warmPredictor(_ handle: OpaquePointer) -> Int32
    func predictorSpec(_ handle: OpaquePointer, isInput: Bool) -> [Int64]
    func predict(_ handle: OpaquePointer, input: [Float], outputElements: Int) -> (status: Int32, output: [Float])
    func destroyPredictor(_ handle: OpaquePointer)
    func submit(_ handle: OpaquePointer, input: [Float], outStatus: UnsafeMutablePointer<Int32>) -> OpaquePointer?
    func pollRun(_ handle: OpaquePointer, outState: UnsafeMutablePointer<Int32>) -> Int32
    func waitRun(_ handle: OpaquePointer, timeoutMs: UInt32) -> Int32
    func cancelRun(_ handle: OpaquePointer) -> Int32
    func runResult(_ handle: OpaquePointer, outputElements: Int) -> (status: Int32, output: [Float])
    func releaseRun(_ handle: OpaquePointer)
}

/// Real bridge: calls only the 21 approved `ef_*` functions from the static
/// CEdgeFlow framework. No ExecuTorch or EdgeFlow internal type appears here.
internal final class CAbiBridge: EdgeFlowNativeBridge {
    private let lock = NSLock()
    private var checked = false

    /// Static linkage means unresolved symbols fail at link/launch time; this
    /// hook stays for parity with the facade contract and dynamic packaging.
    func loadError() -> String? {
        lock.lock()
        defer { lock.unlock() }
        if checked { return nil }
        checked = true
        return nil
    }

    func abiVersion() -> UInt32 { ef_abi_version() }

    func version() -> String { String(cString: ef_version()) }

    func statusString(_ status: Int32) -> String { String(cString: ef_status_string(status)) }

    func lastErrorMessage() -> String { String(cString: ef_last_error_message()) }

    func createEngine(
        maxSessions: UInt32,
        storageRoot: String,
        outStatus: UnsafeMutablePointer<Int32>
    ) -> OpaquePointer? {
        var engine: OpaquePointer?
        let status: Int32 = storageRoot.withCString { root in
            var config = ef_engine_config_t()
            config.struct_size = UInt32(MemoryLayout<ef_engine_config_t>.size)
            config.struct_version = UInt32(EF_ENGINE_CONFIG_VERSION)
            config.max_sessions = maxSessions
            config.storage_root = root
            config.flags = 0
            return ef_engine_create(&config, &engine)
        }
        outStatus.pointee = status
        return status == EF_OK ? engine : nil
    }

    func destroyEngine(_ handle: OpaquePointer) {
        ef_engine_destroy(handle)
    }

    func createPredictor(
        engine: OpaquePointer,
        modelName: String,
        outStatus: UnsafeMutablePointer<Int32>
    ) -> OpaquePointer? {
        var predictor: OpaquePointer?
        let status = modelName.withCString { name in
            ef_predictor_create(engine, name, &predictor)
        }
        outStatus.pointee = status
        return status == EF_OK ? predictor : nil
    }

    func warmPredictor(_ handle: OpaquePointer) -> Int32 {
        ef_predictor_warm(handle)
    }

    func predictorSpec(_ handle: OpaquePointer, isInput: Bool) -> [Int64] {
        var desc = ef_tensor_desc_t()
        desc.struct_size = UInt32(MemoryLayout<ef_tensor_desc_t>.size)
        desc.struct_version = UInt32(EF_TENSOR_DESC_VERSION)
        let status = isInput
            ? ef_predictor_input_spec(handle, &desc)
            : ef_predictor_output_spec(handle, &desc)

        var values = [Int64](repeating: 0, count: 12)
        values[0] = Int64(status)
        values[1] = Int64(desc.dtype)
        values[2] = Int64(desc.rank)
        withUnsafeBytes(of: &desc.shape) { raw in
            let shape = raw.bindMemory(to: Int64.self)
            for index in 0..<min(8, shape.count) {
                values[3 + index] = shape[index]
            }
        }
        values[11] = Int64(desc.data_size)
        return values
    }

    func predict(_ handle: OpaquePointer, input: [Float], outputElements: Int) -> (status: Int32, output: [Float]) {
        var desc = ef_tensor_desc_t()
        desc.struct_size = UInt32(MemoryLayout<ef_tensor_desc_t>.size)
        desc.struct_version = UInt32(EF_TENSOR_DESC_VERSION)
        guard ef_predictor_input_spec(handle, &desc) == Int32(EF_OK) else {
            return (Int32(EF_INVALID_ARGUMENT), [])
        }

        var buffer: OpaquePointer?
        var status: Int32 = Int32(EF_OK)
        input.withUnsafeBufferPointer { raw in
            desc.data = UnsafeMutableRawPointer(mutating: raw.baseAddress)
            desc.data_size = raw.count * MemoryLayout<Float>.size
            status = ef_predictor_predict(handle, &desc, &buffer)
        }
        guard status == Int32(EF_OK), let outputBuffer = buffer else { return (status, []) }
        defer { ef_buf_release(outputBuffer) }
        return copyOutput(outputBuffer, elements: outputElements)
    }

    private func copyOutput(_ buffer: OpaquePointer, elements: Int) -> (status: Int32, output: [Float]) {
        var view: UnsafeRawPointer?
        var size = 0
        let status = ef_buf_data(buffer, &view, &size)
        guard status == Int32(EF_OK), let bytes = view else { return (status, []) }
        guard size == elements * MemoryLayout<Float>.size else {
            return (Int32(EF_RUNTIME_ERROR), [])
        }
        let pointer = bytes.bindMemory(to: Float.self, capacity: elements)
        return (Int32(EF_OK), Array(UnsafeBufferPointer(start: pointer, count: elements)))
    }

    func destroyPredictor(_ handle: OpaquePointer) {
        ef_predictor_destroy(handle)
    }

    func submit(_ handle: OpaquePointer, input: [Float], outStatus: UnsafeMutablePointer<Int32>) -> OpaquePointer? {
        var desc = ef_tensor_desc_t()
        desc.struct_size = UInt32(MemoryLayout<ef_tensor_desc_t>.size)
        desc.struct_version = UInt32(EF_TENSOR_DESC_VERSION)
        guard ef_predictor_input_spec(handle, &desc) == Int32(EF_OK) else {
            outStatus.pointee = Int32(EF_INVALID_ARGUMENT)
            return nil
        }
        var run: OpaquePointer?
        var status: Int32 = Int32(EF_OK)
        input.withUnsafeBufferPointer { raw in
            desc.data = UnsafeMutableRawPointer(mutating: raw.baseAddress)
            desc.data_size = raw.count * MemoryLayout<Float>.size
            status = ef_predictor_submit(handle, &desc, &run)
        }
        outStatus.pointee = status
        return status == Int32(EF_OK) ? run : nil
    }

    func pollRun(_ handle: OpaquePointer, outState: UnsafeMutablePointer<Int32>) -> Int32 {
        var state: ef_run_state_t = EF_RUN_QUEUED
        let status = ef_run_poll(handle, &state)
        outState.pointee = Int32(state.rawValue)
        return status
    }

    func waitRun(_ handle: OpaquePointer, timeoutMs: UInt32) -> Int32 {
        ef_run_wait(handle, timeoutMs)
    }

    func cancelRun(_ handle: OpaquePointer) -> Int32 {
        ef_run_cancel(handle)
    }

    func runResult(_ handle: OpaquePointer, outputElements: Int) -> (status: Int32, output: [Float]) {
        var buffer: OpaquePointer?
        let status = ef_run_result(handle, &buffer)
        guard status == EF_OK, let outputBuffer = buffer else { return (status, []) }
        defer { ef_buf_release(outputBuffer) }
        return copyOutput(outputBuffer, elements: outputElements)
    }

    func releaseRun(_ handle: OpaquePointer) {
        ef_run_release(handle)
    }
}

/// Entry point: version info and engine creation.
public enum EdgeFlow {
    internal static var bridge: EdgeFlowNativeBridge = CAbiBridge()

    public static func abiVersion() -> UInt32 { bridge.abiVersion() }

    public static func version() -> String { bridge.version() }

    public static func loadError() -> String? { bridge.loadError() }

    public static func isAvailable() -> Bool { loadError() == nil }

    public static func engine(maxSessions: UInt32, storageRoot: String) -> EdgeFlowResult<EdgeFlowEngine> {
        EdgeFlowEngine.create(using: bridge, maxSessions: maxSessions, storageRoot: storageRoot)
    }
}

internal func errorForStatus(_ bridge: EdgeFlowNativeBridge, _ status: Int32) -> EdgeFlowError {
    let name = bridge.statusString(status)
    let raw = bridge.lastErrorMessage()
    return EdgeFlowError(status: status, statusName: name, message: raw.isEmpty ? name : raw)
}

internal func closedError(_ bridge: EdgeFlowNativeBridge, _ what: String) -> EdgeFlowError {
    EdgeFlowError(
        status: EdgeFlowStatus.invalidHandle,
        statusName: bridge.statusString(EdgeFlowStatus.invalidHandle),
        message: "\(what) is closed"
    )
}

internal func loadErrorFor(_ bridge: EdgeFlowNativeBridge, _ message: String) -> EdgeFlowError {
    EdgeFlowError(
        status: EdgeFlowStatus.notSupported,
        statusName: bridge.statusString(EdgeFlowStatus.notSupported),
        message: message
    )
}

internal func internalErrorFor(_ bridge: EdgeFlowNativeBridge, _ message: String) -> EdgeFlowError {
    EdgeFlowError(
        status: EdgeFlowStatus.internalError,
        statusName: bridge.statusString(EdgeFlowStatus.internalError),
        message: message
    )
}

/// Closeable owner of one `ef_engine_t` handle.
public final class EdgeFlowEngine {
    private let bridge: EdgeFlowNativeBridge
    private let lock = NSLock()
    private var handle: OpaquePointer?

    public var isClosed: Bool {
        lock.lock()
        defer { lock.unlock() }
        return handle == nil
    }

    internal init(bridge: EdgeFlowNativeBridge, handle: OpaquePointer) {
        self.bridge = bridge
        self.handle = handle
    }

    public static func create(maxSessions: UInt32, storageRoot: String) -> EdgeFlowResult<EdgeFlowEngine> {
        create(using: EdgeFlow.bridge, maxSessions: maxSessions, storageRoot: storageRoot)
    }

    internal static func create(
        using bridge: EdgeFlowNativeBridge,
        maxSessions: UInt32,
        storageRoot: String
    ) -> EdgeFlowResult<EdgeFlowEngine> {
        if let loadError = bridge.loadError() {
            return .failure(loadErrorFor(bridge, loadError))
        }
        var status: Int32 = EdgeFlowStatus.ok
        guard let handle = bridge.createEngine(
            maxSessions: maxSessions,
            storageRoot: storageRoot,
            outStatus: &status
        ) else {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(EdgeFlowEngine(bridge: bridge, handle: handle))
    }

    public func createPredictor(modelName: String) -> EdgeFlowResult<EdgeFlowPredictor> {
        if let loadError = bridge.loadError() {
            return .failure(loadErrorFor(bridge, loadError))
        }
        lock.lock()
        let current = handle
        lock.unlock()
        guard let engineHandle = current else { return .failure(closedError(bridge, "engine")) }
        var status: Int32 = EdgeFlowStatus.ok
        guard let predictor = bridge.createPredictor(
            engine: engineHandle,
            modelName: modelName,
            outStatus: &status
        ) else {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(EdgeFlowPredictor(bridge: bridge, handle: predictor))
    }

    /// Runs `createPredictor` on `workQueue`; `completion` is delivered on `completionQueue`.
    public func createPredictorAsync(
        modelName: String,
        workQueue: DispatchQueue,
        completionQueue: DispatchQueue,
        completion: @escaping (EdgeFlowResult<EdgeFlowPredictor>) -> Void
    ) {
        workQueue.async { [weak self] in
            let result: EdgeFlowResult<EdgeFlowPredictor>
            if let self = self {
                result = self.createPredictor(modelName: modelName)
            } else {
                result = .failure(closedError(EdgeFlow.bridge, "engine"))
            }
            completionQueue.async { completion(result) }
        }
    }

    public func close() {
        lock.lock()
        let current = handle
        handle = nil
        lock.unlock()
        if let current = current {
            bridge.destroyEngine(current)
        }
    }

    deinit { close() }
}

/// Closeable owner of one `ef_predictor_t` handle.
public final class EdgeFlowPredictor {
    private let bridge: EdgeFlowNativeBridge
    private let lock = NSLock()
    private var handle: OpaquePointer?

    public var isClosed: Bool {
        lock.lock()
        defer { lock.unlock() }
        return handle == nil
    }

    internal init(bridge: EdgeFlowNativeBridge, handle: OpaquePointer) {
        self.bridge = bridge
        self.handle = handle
    }

    public var inputSpec: EdgeFlowResult<TensorSpec> { spec(isInput: true) }

    public var outputSpec: EdgeFlowResult<TensorSpec> { spec(isInput: false) }

    private func currentHandle() -> OpaquePointer? {
        lock.lock()
        defer { lock.unlock() }
        return handle
    }

    private func spec(isInput: Bool) -> EdgeFlowResult<TensorSpec> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "predictor"))
        }
        let values = bridge.predictorSpec(current, isInput: isInput)
        let status = Int32(values[0])
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(TensorSpec(
            dtype: Int32(values[1]),
            rank: Int32(values[2]),
            shape: Array(values[3...10]),
            dataSize: Int(values[11])
        ))
    }

    public func warm() -> EdgeFlowResult<Void> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "predictor"))
        }
        let status = bridge.warmPredictor(current)
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(())
    }

    public func warmAsync(
        workQueue: DispatchQueue,
        completionQueue: DispatchQueue,
        completion: @escaping (EdgeFlowResult<Void>) -> Void
    ) {
        workQueue.async { [weak self] in
            let result: EdgeFlowResult<Void>
            if let self = self {
                result = self.warm()
            } else {
                result = .failure(closedError(EdgeFlow.bridge, "predictor"))
            }
            completionQueue.async { completion(result) }
        }
    }

    /// Synchronous prediction on the calling thread — call from a worker queue, never the main thread.
    public func predict(input: [Float]) -> EdgeFlowResult<[Float]> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "predictor"))
        }
        let spec: TensorSpec
        switch outputSpec {
        case let .failure(error):
            return .failure(error)
        case let .success(value):
            spec = value
        }
        guard spec.elementCount >= 0, spec.elementCount <= Int(Int32.max) else {
            return .failure(internalErrorFor(bridge, "output contract size is invalid: \(spec.dataSize) bytes"))
        }
        let (status, output) = bridge.predict(current, input: input, outputElements: spec.elementCount)
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(output)
    }

    public func submit(input: [Float]) -> EdgeFlowResult<EdgeFlowRun> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "predictor"))
        }
        let spec: TensorSpec
        switch outputSpec {
        case let .failure(error):
            return .failure(error)
        case let .success(value):
            spec = value
        }
        guard spec.elementCount >= 0, spec.elementCount <= Int(Int32.max) else {
            return .failure(internalErrorFor(bridge, "output contract size is invalid"))
        }
        var status: Int32 = EdgeFlowStatus.ok
        guard let run = bridge.submit(current, input: input, outStatus: &status) else {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(EdgeFlowRun(bridge: bridge, handle: run, outputElements: spec.elementCount))
    }

    /// Runs submit -> wait -> result on `workQueue` and delivers the copied output on `completionQueue`.
    public func predictAsync(
        input: [Float],
        workQueue: DispatchQueue,
        completionQueue: DispatchQueue,
        completion: @escaping (EdgeFlowResult<[Float]>) -> Void
    ) {
        workQueue.async { [weak self] in
            let result: EdgeFlowResult<[Float]>
            if let self = self {
                result = self.predictViaRun(input: input)
            } else {
                result = .failure(closedError(EdgeFlow.bridge, "predictor"))
            }
            completionQueue.async { completion(result) }
        }
    }

    /// Submit, wait (on the calling thread), copy the result and release — use from a worker queue.
    public func predictViaRun(input: [Float], timeoutMs: UInt32 = 30_000) -> EdgeFlowResult<[Float]> {
        let run: EdgeFlowRun
        switch submit(input: input) {
        case let .failure(error):
            return .failure(error)
        case let .success(value):
            run = value
        }
        defer { run.close() }
        return run.awaitResult(timeoutMs: timeoutMs)
    }

    public func close() {
        lock.lock()
        let current = handle
        handle = nil
        lock.unlock()
        if let current = current {
            bridge.destroyPredictor(current)
        }
    }

    deinit { close() }
}

/// Closeable owner of one `ef_run_t` handle returned by `ef_predictor_submit`.
public final class EdgeFlowRun {
    private let bridge: EdgeFlowNativeBridge
    private let lock = NSLock()
    private var handle: OpaquePointer?
    private let outputElements: Int

    public var isClosed: Bool {
        lock.lock()
        defer { lock.unlock() }
        return handle == nil
    }

    internal init(bridge: EdgeFlowNativeBridge, handle: OpaquePointer, outputElements: Int) {
        self.bridge = bridge
        self.handle = handle
        self.outputElements = outputElements
    }

    private func currentHandle() -> OpaquePointer? {
        lock.lock()
        defer { lock.unlock() }
        return handle
    }

    public func poll() -> EdgeFlowResult<RunState> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "run"))
        }
        var state: Int32 = 0
        let status = bridge.pollRun(current, outState: &state)
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        guard let parsed = RunState(rawValue: state) else {
            return .failure(internalErrorFor(bridge, "unknown run state \(state)"))
        }
        return .success(parsed)
    }

    /// Blocks the calling thread until terminal state or timeout — never call on the main thread.
    public func wait(timeoutMs: UInt32) -> EdgeFlowResult<Void> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "run"))
        }
        let status = bridge.waitRun(current, timeoutMs: timeoutMs)
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(())
    }

    public func cancel() -> EdgeFlowResult<Void> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "run"))
        }
        let status = bridge.cancelRun(current)
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(())
    }

    public func result() -> EdgeFlowResult<[Float]> {
        guard let current = currentHandle() else {
            return .failure(closedError(bridge, "run"))
        }
        let (status, output) = bridge.runResult(current, outputElements: outputElements)
        if status != EdgeFlowStatus.ok {
            return .failure(errorForStatus(bridge, status))
        }
        return .success(output)
    }

    internal func awaitResult(timeoutMs: UInt32) -> EdgeFlowResult<[Float]> {
        switch wait(timeoutMs: timeoutMs) {
        case let .failure(error):
            return .failure(error)
        case .success:
            return result()
        }
    }

    public func close() {
        lock.lock()
        let current = handle
        handle = nil
        lock.unlock()
        if let current = current {
            bridge.releaseRun(current)
        }
    }

    deinit { close() }
}
