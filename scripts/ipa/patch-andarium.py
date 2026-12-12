#!/usr/bin/env python3
"""Point an Andarium checkout at the Linux runtime and the bundled iLinux root."""

from __future__ import annotations

import sys
from pathlib import Path


def replace(path: Path, old: str, new: str, count: int = 1) -> None:
    text = path.read_text(encoding="utf-8")
    found = text.count(old)
    if found < count:
        raise SystemExit(f"{path}: expected {old!r} at least {count} time(s), found {found}")
    path.write_text(text.replace(old, new, count), encoding="utf-8")


def main() -> None:
    root = Path(sys.argv[1]).resolve()
    runtime = root / "Andarium/Andarium/Live/LiveRuntime.swift"
    model = root / "Andarium/Andarium/Shared/Model.swift"
    boot = root / "Andarium/Andarium/Shared/BootView.swift"
    project = root / "Andarium/Andarium.xcodeproj/project.xcproj"
    if not runtime.is_file() or not project.is_file():
        raise SystemExit(f"not an Andarium tree: {root}")

    replace(
        runtime,
        "    /// The loader's flavour for the Android runtime.\n"
        "    private static let androidFlavor: UInt32 = 1\n",
        "    /// The loader's flavour for the Linux runtime.\n"
        "    private static let linuxFlavor: UInt32 = 0\n",
    )
    replace(runtime, "androidFlavor", "linuxFlavor", count=3)

    prepare = '''
    /// The bundled iLinux root, copied where the kernel command line can name it,
    /// and a fresh overlay disk. The copy is not writable: an ext4 root the
    /// runtime accepts has no write bit.
    nonisolated static func prepareLinuxDisks() throws -> (rootfs: String, overlay: String) {
        let bundle = Bundle.main
        let candidates = [
            bundle.url(forResource: "ivm-root", withExtension: "ext4", subdirectory: "andarium-system"),
            bundle.url(forResource: "ivm-root", withExtension: "ext4"),
            bundle.bundleURL.appendingPathComponent("andarium-system/ivm-root.ext4"),
            bundle.bundleURL.appendingPathComponent("ivm-root.ext4"),
        ]
        guard let source = candidates.compactMap({ $0 }).first(where: {
            FileManager.default.fileExists(atPath: $0.path)
        }) else {
            throw CocoaError(.fileNoSuchFile)
        }
        let directory = FileManager.default.temporaryDirectory
        let rootfs = directory.appendingPathComponent("ivm-root.ext4")
        let overlay = directory.appendingPathComponent("ivm-overlay.ext4")
        let files = FileManager.default
        if files.fileExists(atPath: rootfs.path) { try files.removeItem(at: rootfs) }
        try files.copyItem(at: source, to: rootfs)
        try files.setAttributes([.posixPermissions: 0o444], ofItemAtPath: rootfs.path)
        if files.fileExists(atPath: overlay.path) { try files.removeItem(at: overlay) }
        guard files.createFile(atPath: overlay.path, contents: nil) else {
            throw CocoaError(.fileWriteUnknown)
        }
        let handle = try FileHandle(forWritingTo: overlay)
        try handle.truncate(atOffset: 52 * 1024 * 1024 * 1024)
        try handle.close()
        return (rootfs.path, overlay.path)
    }

'''
    replace(runtime, "    private func launch(\n", prepare + "    private func launch(\n")

    replace(
        runtime,
        "        let worker = Thread {\n",
        "        let linuxDisks: (rootfs: String, overlay: String)\n"
        "        do {\n"
        "            linuxDisks = try Self.prepareLinuxDisks()\n"
        "        } catch {\n"
        "            end(startFailure: \"the Linux root could not be prepared\")\n"
        "            return\n"
        "        }\n"
        "        let rootfsPath = linuxDisks.rootfs\n"
        "        let overlayPath = linuxDisks.overlay\n"
        "        let worker = Thread {\n",
    )
    replace(
        runtime,
        "                safeBoot: safeBoot, edgesValue: edgesTold?.value\n"
        "            )\n",
        "                safeBoot: safeBoot, edgesValue: edgesTold?.value,\n"
        "                rootfsPath: rootfsPath, overlayPath: overlayPath\n"
        "            )\n",
    )
    replace(
        runtime,
        "        safeBoot: Bool, edgesValue: String?\n"
        "    ) -> Int32 {\n",
        "        safeBoot: Bool, edgesValue: String?, rootfsPath: String, overlayPath: String\n"
        "    ) -> Int32 {\n",
    )
    replace(
        runtime,
        "        return dataDiskPath.withCString { dataDisk in\n",
        "        return rootfsPath.withCString { rootfs in\n"
        "            overlayPath.withCString { overlay in\n"
        "        return dataDiskPath.withCString { dataDisk in\n",
    )
    replace(
        runtime,
        "                                request.android_display_edges = UnsafePointer(edgesText)\n"
        "                                return withUnsafePointer(to: &request) { kernarium_runtime_loader_run(view, $0) }\n",
        "                                request.android_display_edges = UnsafePointer(edgesText)\n"
        "                                request.rootfs_path = rootfs\n"
        "                                request.overlay_path = overlay\n"
        "                                return withUnsafePointer(to: &request) { kernarium_runtime_loader_run(view, $0) }\n",
    )
    # The two withCString wrappers opened above the existing data-disk closure.
    replace(
        runtime,
        "            }\n"
        "        }\n"
        "    }\n"
        "\n"
        "    private nonisolated static func withOptionalCString",
        "            }\n"
        "        }\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "\n"
        "    private nonisolated static func withOptionalCString",
    )

    replace(
        model,
        "    var preparingDisk = false\n    var diskProgress: Double?\n",
        "    var preparingDisk = false\n    var diskProgress: Double?\n"
        "    /// The guest's report of the Apple firmware download, from 0 to 1.\n"
        "    var firmwareFraction: Double?\n"
        "    var firmwareLabel = \"\"\n",
    )
    replace(
        runtime,
        "    /// The sink of the run's console; a test sets its own.\n    var console: ConsoleSink?\n",
        "    /// The sink of the run's console; a test sets its own.\n    var console: ConsoleSink?\n"
        "    /// The tail of a console chunk that did not end on a newline.\n"
        "    private var firmwareConsole = \"\"\n",
    )
    replace(
        runtime,
        "        kernarium_runtime_loader_set_console_output_handler { data in sink.feed(data) }\n",
        "        kernarium_runtime_loader_set_console_output_handler { [weak self] data in\n"
        "            self?.takeFirmwareProgress(data)\n"
        "        }\n",
    )
    replace(
        runtime,
        "    func makeConsoleSink() -> ConsoleSink {\n",
        '''    private func takeFirmwareProgress(_ data: Data) {
        console?.feed(data)
        firmwareConsole.append(String(decoding: data, as: UTF8.self))
        if firmwareConsole.count > 8192 {
            firmwareConsole.removeFirst(firmwareConsole.count - 4096)
        }
        while let end = firmwareConsole.firstIndex(of: "\\n") {
            let line = firmwareConsole[..<end].trimmingCharacters(in: .whitespacesAndNewlines)
            firmwareConsole.removeSubrange(...end)
            guard let mark = line.range(of: "LINARIUM_PROGRESS ") else { continue }
            let rest = line[mark.upperBound...]
            let parts = rest.split(separator: " ", maxSplits: 1, omittingEmptySubsequences: true)
            guard let head = parts.first, let fraction = Double(head) else { continue }
            model?.firmwareFraction = min(1, max(0, fraction))
            model?.firmwareLabel = parts.count > 1 ? String(parts[1]) : "iOS"
        }
    }

    func makeConsoleSink() -> ConsoleSink {
''',
    )
    replace(
        boot,
        '''        VStack(spacing: 0) {
            statusLine(frozen: frozen != nil && !clockRuns)
''',
        '''        VStack(spacing: 0) {
            statusLine(frozen: frozen != nil && !clockRuns)
            FirmwareProgressCard(label: model.firmwareLabel, fraction: model.firmwareFraction)
''',
    )
    replace(
        boot,
        '''/// The boot screen's panels: a flat translucent fill over the dimmed
''',
        '''/// The first-boot download and install, shown from the first moment so a
/// guest that has not reported yet still has a spinner.
struct FirmwareProgressCard: View {
    let label: String
    let fraction: Double?

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(label.isEmpty ? "Starting" : label)
                .font(.headline)
            if let fraction = fraction {
                ProgressBar(value: min(1, max(0, fraction)), height: 12, label: label.isEmpty ? "Starting" : label)
                Text("\\(Int((min(1, max(0, fraction)) * 100).rounded()))%")
                    .font(.caption.monospacedDigit())
                    .foregroundStyle(.secondary)
            } else {
                ProgressView()
                    .progressViewStyle(.linear)
                    .tint(Color.accentColor)
                    .frame(maxWidth: .infinity, minHeight: 12)
            }
        }
        .padding(16)
        .frame(maxWidth: 640, alignment: .leading)
        .frame(maxWidth: .infinity)
        .background(
            Color(.secondarySystemGroupedBackground).opacity(0.92),
            in: .rect(cornerRadius: 22, style: .continuous))
        .padding(.horizontal, 20)
        .padding(.top, 4)
    }
}

/// The boot screen's panels: a flat translucent fill over the dimmed
''',
    )
    session = root / "Andarium/Andarium/Live/SessionView.swift"
    replace(
        session,
        '''        content
            // The text message bar, over Android and above the keyboard.
            .overlay(alignment: .bottom) { TextMessageBarOverlay() }
''',
        '''        content
            .overlay(alignment: .top) {
                if model.firmwareFraction.map({ $0 < 1 }) ?? true {
                    FirmwareProgressCard(label: model.firmwareLabel, fraction: model.firmwareFraction)
                        .padding(.top, 8)
                }
            }
            // The text message bar, over Android and above the keyboard.
            .overlay(alignment: .bottom) { TextMessageBarOverlay() }
''',
    )
    replace(project, "KRuntime_Android_6_18_4K", "KRuntime_6_18_4K")
    replace(project, '"com.imxieyi.andarium"', '"dev.ivm.linarium"')
    text = project.read_text(encoding="utf-8")
    text = text.replace('"INFOPLIST_KEY_CFBundleDisplayName": "Andarium"',
                        '"INFOPLIST_KEY_CFBundleDisplayName": "Linarium"')
    project.write_text(text, encoding="utf-8")
    print(f"patched {root}")


if __name__ == "__main__":
    main()
