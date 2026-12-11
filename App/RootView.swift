// SPDX-License-Identifier: GPL-3.0-or-later

import LinariumCore
import SwiftUI

struct RootView: View {
    private let guest = IvmGuest(kernelPath: "Image", initrdPath: "ivm.cpio")

    var body: some View {
        NavigationStack {
            List {
                Section {
                    Text("Installs on this iPhone or iPad. A guest does not start from this build: Linarium has no hypervisor, and this copy has no Linux kernel.")
                }
                Section("In the app") {
                    piece("iLinux", present: bundled("ilinux-aarch64", ext: nil))
                    piece("Initramfs", present: bundled("ivm", ext: "cpio"))
                    piece("Linux kernel", present: bundled("Image", ext: nil))
                }
                Section("Boot plan") {
                    LabeledContent("Check", value: planTitle)
                    Text(guest.commandLine())
                        .font(.footnote.monospaced())
                        .textSelection(.enabled)
                    if case .warning(let message) = guest.validate() {
                        Text(message)
                    }
                    if case .rejected(let message) = guest.validate() {
                        Text(message)
                    }
                }
            }
            .navigationTitle("iVM")
        }
    }

    private var planTitle: String {
        switch guest.validate() {
        case .ok: return "Valid"
        case .warning: return "Warning"
        case .rejected: return "Rejected"
        }
    }

    private func bundled(_ name: String, ext: String?) -> Bool {
        Bundle.main.url(forResource: name, withExtension: ext) != nil
    }

    private func piece(_ name: String, present: Bool) -> some View {
        LabeledContent(name, value: present ? "Included" : "Not included")
    }
}
