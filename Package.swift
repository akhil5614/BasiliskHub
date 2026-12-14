// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "BasiliskHub",
    platforms: [
        .macOS(.v13)
    ],
    products: [
        .executable(name: "BasiliskHub", targets: ["BasiliskHub"])
    ],
    targets: [
        .target(
            name: "RazerHID",
            path: "Sources/RazerHID",
            publicHeadersPath: "include",
            linkerSettings: [
                .linkedFramework("IOKit"),
                .linkedFramework("CoreFoundation")
            ]
        ),
        .executableTarget(
            name: "BasiliskHub",
            dependencies: ["RazerHID"],
            path: "Sources/BasiliskHub",
            linkerSettings: [
                .linkedFramework("AppKit"),
                .linkedFramework("SwiftUI"),
                .linkedFramework("IOKit"),
                .linkedFramework("ApplicationServices"),
                .linkedFramework("CoreGraphics")
            ]
        )
    ]
)
