// swift-tools-version: 5.9
// SPDX-License-Identifier: GPL-3.0-or-later

import PackageDescription

let package = Package(
    name: "Linarium",
    platforms: [
        .iOS("17.0"),
        .macOS("14.0"),
    ],
    products: [
        .library(name: "LinariumCore", targets: ["LinariumCore"]),
    ],
    targets: [
        .target(
            name: "CLinarium",
            path: "CLinarium",
            exclude: ["test_plan.c"],
            publicHeadersPath: "include"
        ),
        .target(
            name: "LinariumCore",
            dependencies: ["CLinarium"],
            path: "Sources/LinariumCore"
        ),
        .testTarget(
            name: "LinariumCoreTests",
            dependencies: ["LinariumCore"],
            path: "Tests/LinariumCoreTests"
        ),
    ]
)
