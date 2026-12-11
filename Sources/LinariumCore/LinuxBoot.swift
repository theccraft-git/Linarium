// SPDX-License-Identifier: GPL-3.0-or-later

import CLinarium

/// What Linarium boots. Flavour 2: a Linux kernel and an initrd.
/// Andarium's flavour is 1, an Android system image. This plan has neither
/// an Android image nor adb.
public struct LinuxBootPlan: Equatable, Sendable {
    public static let linuxFlavor: UInt32 = LINARIUM_FLAVOR_LINUX

    public var kernelPath: String
    public var initrdPath: String
    public var commandLine: String
    public var memoryMiB: UInt32
    public var processorCount: UInt32

    public init(kernelPath: String, initrdPath: String, commandLine: String, memoryMiB: UInt32, processorCount: UInt32) {
        self.kernelPath = kernelPath
        self.initrdPath = initrdPath
        self.commandLine = commandLine
        self.memoryMiB = memoryMiB
        self.processorCount = processorCount
    }

    public func validate() -> LinuxBootCheck {
        evaluate(ivm: false)
    }

    fileprivate func evaluate(ivm: Bool) -> LinuxBootCheck {
        let box = TextBox()
        let code: Int32 = kernelPath.withCString { kernel in
            initrdPath.withCString { initrd in
                commandLine.withCString { command in
                    var plan = LinariumPlan(
                        kernel_path: kernel,
                        initrd_path: initrd,
                        command_line: command,
                        memory_mib: memoryMiB,
                        processor_count: processorCount)
                    var storage = [CChar](repeating: 0, count: 512)
                    let result = storage.withUnsafeMutableBufferPointer { buf -> Int32 in
                        guard let base = buf.baseAddress else { return -1 }
                        if ivm {
                            return ivm_guest_validate(&plan, base, buf.count)
                        }
                        return linarium_plan_validate(&plan, base, buf.count)
                    }
                    box.text = String(cString: storage)
                    return result
                }
            }
        }
        return LinuxBootCheck(code: code, message: box.text)
    }
}

public enum LinuxBootCheck: Equatable, Sendable {
    case ok
    case warning(String)
    case rejected(String)

    fileprivate init(code: Int32, message: String) {
        switch code {
        case 0: self = .ok
        case 1: self = .warning(message)
        default: self = .rejected(message.isEmpty ? "rejected" : message)
        }
    }
}

private final class TextBox {
    var text = ""
}

/// iVM's guest: Linarium's Linux boot, with iLinux started by init.
public struct IvmGuest: Equatable, Sendable {
    public var memoryMiB: UInt32
    public var processorCount: UInt32
    public var refreshHz: UInt32
    public var kernelPath: String
    public var initrdPath: String
    public var home: String
    public var scanout: String
    public var framebuffer: String

    public init(
        kernelPath: String,
        initrdPath: String,
        memoryMiB: UInt32 = 6144,
        processorCount: UInt32 = 4,
        refreshHz: UInt32 = 120,
        home: String = "/var/ivm",
        scanout: String = "/run/ivm/scanout",
        framebuffer: String = "/dev/fb0"
    ) {
        self.memoryMiB = memoryMiB
        self.processorCount = processorCount
        self.refreshHz = refreshHz
        self.kernelPath = kernelPath
        self.initrdPath = initrdPath
        self.home = home
        self.scanout = scanout
        self.framebuffer = framebuffer
    }

    public func commandLine() -> String {
        var storage = [CChar](repeating: 0, count: 512)
        let ok: Int32 = storage.withUnsafeMutableBufferPointer { buf in
            guard let base = buf.baseAddress else { return -1 }
            return home.withCString { homePath in
                scanout.withCString { scanoutPath in
                    framebuffer.withCString { fbPath in
                        ivm_default_command_line(base, buf.count, homePath, scanoutPath, fbPath, refreshHz)
                    }
                }
            }
        }
        if ok != 0 { return "" }
        return String(cString: storage)
    }

    public func plan() -> LinuxBootPlan {
        LinuxBootPlan(
            kernelPath: kernelPath,
            initrdPath: initrdPath,
            commandLine: commandLine(),
            memoryMiB: memoryMiB,
            processorCount: processorCount)
    }

    public func validate() -> LinuxBootCheck {
        plan().evaluate(ivm: true)
    }
}
