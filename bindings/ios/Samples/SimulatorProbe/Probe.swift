// W7-A05 — iOS simulator runtime probe.
//
// A minimal iOS app bundle that links the static CEdgeFlow framework slice and
// exercises the Swift facade on an actual iOS simulator runtime: version/status
// strings, invalid-config error mapping, engine lifecycle, unknown-model
// NOT_FOUND (standalone core registers no executor), idempotent close and local
// closed-engine rejection. Results are written to Documents/probe-result.txt in
// the app container (and printed), read back with `simctl get_app_container`.
import Foundation
import UIKit

@main
final class ProbeAppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(
        _ application: UIApplication,
        didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]? = nil
    ) -> Bool {
        let code = Self.runProbe()
        fflush(stdout)
        exit(code)
    }

    private static func runProbe() -> Int32 {
        var failures = 0
        var lines: [String] = []
        func check(_ condition: Bool, _ what: String) {
            if condition {
                lines.append("PASS \(what)")
            } else {
                lines.append("FAIL \(what)")
                failures += 1
            }
        }

        check(EdgeFlow.loadError() == nil, "native library embedded and linked")
        check(EdgeFlow.abiVersion() > 0, "ef_abi_version positive")
        check(!EdgeFlow.version().isEmpty, "ef_version non-empty")

        let invalid = EdgeFlow.engine(maxSessions: 0, storageRoot: "sim-probe")
        if case let .failure(error) = invalid {
            check(error.status == EdgeFlowStatus.invalidArgument, "invalid config maps to INVALID_ARGUMENT")
            check(!error.message.isEmpty, "error message copied")
        } else {
            check(false, "invalid config rejected")
        }

        let created = EdgeFlow.engine(maxSessions: 2, storageRoot: "sim-probe")
        guard case let .success(engine) = created else {
            check(false, "engine create succeeds")
            lines.append("SIMULATOR PROBE FAILED")
            Self.write(lines)
            return 1
        }
        check(true, "engine create succeeds")

        let missing = engine.createPredictor(modelName: "model-not-registered")
        if case let .failure(error) = missing {
            check(error.status == EdgeFlowStatus.notFound, "unknown model maps to NOT_FOUND")
        } else {
            check(false, "unknown model rejected")
        }

        engine.close()
        engine.close()
        check(engine.isClosed, "close is idempotent")

        let closed = engine.createPredictor(modelName: "model-not-registered")
        if case let .failure(error) = closed {
            check(
                error.status == EdgeFlowStatus.invalidHandle && error.message == "engine is closed",
                "closed engine rejects locally"
            )
        } else {
            check(false, "closed engine rejects locally")
        }

        // W8-A03: 25 repeated create/error/close cycles on the simulator runtime.
        var cleanCycles = true
        for _ in 0..<25 {
            guard case let .success(cycleEngine) = EdgeFlow.engine(maxSessions: 2, storageRoot: "sim-probe") else {
                cleanCycles = false
                break
            }
            if case let .failure(cycleError) = cycleEngine.createPredictor(modelName: "model-not-registered"),
               cycleError.status == EdgeFlowStatus.notFound {
                // expected structured rejection on every cycle
            } else {
                cleanCycles = false
                break
            }
            cycleEngine.close()
            cycleEngine.close()
            if !cycleEngine.isClosed { cleanCycles = false; break }
            if case .failure = cycleEngine.createPredictor(modelName: "model-not-registered") {
                // expected local rejection after close
            } else {
                cleanCycles = false
                break
            }
        }
        check(cleanCycles, "25 repeated lifecycle cycles clean")

        lines.append(failures == 0 ? "SIMULATOR PROBE OK" : "SIMULATOR PROBE FAILED")
        Self.write(lines)
        return failures == 0 ? 0 : 1
    }

    private static func write(_ lines: [String]) {
        let text = lines.joined(separator: "\n") + "\n"
        for line in lines {
            print(line)
        }
        if let directory = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first {
            let file = directory.appendingPathComponent("probe-result.txt")
            try? text.write(to: file, atomically: true, encoding: .utf8)
        }
    }
}
