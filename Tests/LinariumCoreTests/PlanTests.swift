// SPDX-License-Identifier: GPL-3.0-or-later

import LinariumCore
import XCTest

final class PlanTests: XCTestCase {
    func testDefaultGuestBootsLinux() {
        let guest = IvmGuest(kernelPath: "Image", initrdPath: "ivm.cpio")
        let line = guest.commandLine()
        XCTAssertTrue(line.contains("init=/sbin/ivm-init"))
        XCTAssertFalse(line.contains("androidboot."))
        if case .ok = guest.validate() {} else {
            XCTFail("expected a valid iVM guest, got \(guest.validate())")
        }
    }

    func testAndroidCommandIsRejected() {
        let plan = LinuxBootPlan(
            kernelPath: "Image",
            initrdPath: "initrd",
            commandLine: "androidboot.hardware=qcom init=/init",
            memoryMiB: 6144,
            processorCount: 4)
        if case .rejected = plan.validate() {} else {
            XCTFail("Android boot was accepted")
        }
    }

    func testSmallMemoryWarns() {
        var guest = IvmGuest(kernelPath: "Image", initrdPath: "ivm.cpio")
        guest.memoryMiB = 2048
        if case .warning = guest.validate() {} else {
            XCTFail("expected a memory warning")
        }
    }
}
