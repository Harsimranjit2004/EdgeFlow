import XCTest
@testable import EdgeFlow

final class EdgeFlowSdkTests: XCTestCase {
    func testSdkInfoAndCapabilityReportAreTruthful() {
        XCTAssertEqual(EDGEFLOW_SDK_VERSION, "2.0.0")
        XCTAssertEqual(EDGEFLOW_SURFACE_VERSION, "edgeflow.sdk.surface.v2")
        XCTAssertEqual(EDGEFLOW_ABI_VERSION_NUMBER, 1)
        XCTAssertEqual(EdgeFlowSdk.sdkInfo.sdkVersion, "2.0.0")
        XCTAssertEqual(EdgeFlowSdk.sdkInfo.abiVersion, 1)
        let report = EdgeFlowSdk.capabilityReport
        XCTAssertEqual(report.count, 11)
        XCTAssertEqual(report.map(\.milestone), ["M0", "M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8", "M9", "M10"])
        XCTAssertEqual(report[0].status, "verified")
        for row in report.dropFirst() {
            XCTAssertEqual(row.status, "gated")
            XCTAssertEqual(row.cAbi, "verified")
            XCTAssertEqual(row.binding, "gated")
            XCTAssertTrue(row.note.contains("deferred"))
        }
    }

    func testAdditiveStatusConstantsMatchCanonicalCodes() {
        let expected: [(Int32, String)] = [
            (EdgeFlowStatus.conflict, "conflict"),
            (EdgeFlowStatus.pinned, "pinned"),
            (EdgeFlowStatus.integrity, "integrity"),
            (EdgeFlowStatus.stale, "stale"),
            (EdgeFlowStatus.quota, "quota"),
            (EdgeFlowStatus.untrusted, "untrusted"),
            (EdgeFlowStatus.archiveRejected, "archive_rejected"),
            (EdgeFlowStatus.busy, "busy"),
        ]
        let bridge = CAbiBridge()
        XCTAssertEqual(expected.map { $0.0 }, [12, 13, 14, 15, 16, 17, 18, 19])
        for (code, _) in expected {
            XCTAssertFalse(bridge.statusString(code).isEmpty)
        }
        XCTAssertEqual(bridge.statusString(EdgeFlowStatus.untrusted), "Untrusted")
        XCTAssertEqual(bridge.statusString(EdgeFlowStatus.busy), "Busy")
    }
}
