// swift-tools-version: 5.9
// W7-A03 — EdgeFlow iOS Swift package (ADR-0013).
//
// CEdgeFlow is the generated static-library xcframework (build-frameworks.sh):
// macOS arm64 slice for `swift test`, iOS simulator + device slices for apps.
import PackageDescription

let package = Package(
    name: "EdgeFlow",
    platforms: [
        .iOS(.v16),
        .macOS(.v13),
    ],
    products: [
        .library(name: "EdgeFlow", targets: ["EdgeFlow"]),
    ],
    targets: [
        .binaryTarget(name: "CEdgeFlow", path: "Artifacts/CEdgeFlow.xcframework"),
        .target(
            name: "EdgeFlow",
            dependencies: ["CEdgeFlow"],
            path: "Sources/EdgeFlow",
            linkerSettings: [
                .linkedLibrary("c++"),
            ]
        ),
        .testTarget(
            name: "EdgeFlowTests",
            dependencies: ["EdgeFlow"],
            path: "Tests/EdgeFlowTests"
        ),
    ]
)
