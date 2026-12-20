import XCTest
@testable import EdgeFlow

/// Real C ABI on the host macOS slice of CEdgeFlow (standalone core, no
/// ExecuTorch). Proves the Swift bridge maps statuses, messages, handles and
/// local closed-owner rejection exactly like the Kotlin and TypeScript facades.
final class EdgeFlowCAbiTests: XCTestCase {
    func testVersionAndStatusStrings() {
        let bridge = CAbiBridge()
        XCTAssertNil(bridge.loadError())
        XCTAssertGreaterThan(bridge.abiVersion(), 0)
        XCTAssertFalse(bridge.version().isEmpty)
        XCTAssertEqual(bridge.statusString(EdgeFlowStatus.invalidArgument), "Invalid argument")
        XCTAssertFalse(bridge.statusString(EdgeFlowStatus.notFound).isEmpty)
    }

    func testInvalidConfigFailsWithCopiedMessage() {
        let bridge = CAbiBridge()
        let result = EdgeFlowEngine.create(using: bridge, maxSessions: 0, storageRoot: "x")
        guard case let .failure(error) = result else { return XCTFail("expected failure") }
        XCTAssertEqual(error.status, EdgeFlowStatus.invalidArgument)
        XCTAssertEqual(error.statusName, bridge.statusString(EdgeFlowStatus.invalidArgument))
        XCTAssertFalse(error.message.isEmpty)
    }

    func testEngineLifecycleAndUnknownModelFailure() {
        let bridge = CAbiBridge()
        let created = EdgeFlowEngine.create(using: bridge, maxSessions: 2, storageRoot: "x")
        guard case let .success(engine) = created else { return XCTFail("engine create failed") }

        // Standalone core registers no executor: the real EF_NOT_FOUND path.
        let missing = engine.createPredictor(modelName: "model-not-registered")
        guard case let .failure(error) = missing else { return XCTFail("expected NOT_FOUND") }
        XCTAssertEqual(error.status, EdgeFlowStatus.notFound)
        XCTAssertFalse(error.message.isEmpty)

        engine.close()
        engine.close()
        XCTAssertTrue(engine.isClosed)

        let closed = engine.createPredictor(modelName: "model-not-registered")
        guard case let .failure(closedError) = closed else { return XCTFail("expected closed failure") }
        XCTAssertEqual(closedError.status, EdgeFlowStatus.invalidHandle)
        XCTAssertEqual(closedError.message, "engine is closed")
    }

    func testSuccessfulCreateClearsLastErrorMessage() {
        let bridge = CAbiBridge()
        let invalid = EdgeFlowEngine.create(using: bridge, maxSessions: 0, storageRoot: "x")
        guard case .failure = invalid else { return XCTFail("expected failure") }
        XCTAssertFalse(bridge.lastErrorMessage().isEmpty)

        let created = EdgeFlowEngine.create(using: bridge, maxSessions: 2, storageRoot: "x")
        guard case let .success(engine) = created else { return XCTFail("engine create failed") }
        XCTAssertEqual(bridge.lastErrorMessage(), "")
        engine.close()
    }
}
