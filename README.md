# Linarium

Linarium boots a Linux kernel on the phone. Andarium boots Android: flavour 1, a LineageOS image, adb, zygote. Linarium's flavour is 2. The guest is a kernel, an initrd and a command line. There is no Android system image and no adb.

The plan lives in `CLinarium` and is wrapped by the `LinariumCore` Swift package.

```swift
let guest = IvmGuest(kernelPath: kernel.path, initrdPath: initrd.path)
guest.validate()   // .ok, .warning, or .rejected
guest.commandLine()
```

`validate()` rejects an `androidboot.` command line. A plain Linux boot (`init=/sbin/init`) is accepted by `LinuxBootPlan` and rejected by `IvmGuest`, which requires `init=/sbin/ivm-init`, a scanout, a framebuffer and a refresh rate from 10 to 240. Guest memory under 4096 MiB is a warning: iOS wants more than a tiny VM, and the phone still has to keep its own system. 6144 MiB and 4 processors is the default. A 6 GB phone cannot give the guest that much; use the ceiling the hypervisor already admits for Andarium.

## Display and touch

The guest kernel should expose:

- a 32-bit framebuffer at `/dev/fb0` (virtio-gpu with framebuffer emulation does this)
- a touchscreen as an evdev node (virtio-input does this)

iLinux copies iOS's dirty rows into that framebuffer and reads touches from evdev. The phone composites the framebuffer with the same Metal view Andarium already uses for a guest. Pixels do not go through SurfaceFlinger, and they are not packed into the 30 Hz panel socket.

```text
CONFIG_VIRTIO=y
CONFIG_DRM_VIRTIO_GPU=y
CONFIG_DRM_FBDEV_EMULATION=y
CONFIG_FB=y
CONFIG_VIRTIO_INPUT=y
CONFIG_INPUT_EVDEV=y
CONFIG_DEVTMPFS=y
CONFIG_TMPFS=y
CONFIG_UNIX=y
```

Use virtio-mmio or virtio-pci, whichever the hypervisor already binds.

## The loader

Andarium starts the guest with `kernarium_runtime_loader_select(1)` and a `kernarium_runtime_boot` full of Android fields. That loader is in `GuestHost`, which is not in this workspace, so Linarium does not relink Andarium's binary.

Flavour 2 is the request to add beside flavour 1: load `kernelPath` and `initrdPath`, pass `commandLine`, give the guest `memoryMiB` and `processorCount`, and attach the data disk. Leave `android_release_path`, adb, zygote and the system image unused. The data disk is an iDroid home directory (`root/sbin/launchd` on it), mounted by `ivm-init` at `ivm.home`.

`CLinarium/test_plan.c` checks the plan. On a Mac, `swift test` in this directory runs the same checks through `LinariumCore`. GitHub Actions runs `scripts/build.sh c` on Linux and `scripts/build.sh swift` on macOS.

## Install

The iPhone app is `iVM`. GitHub Actions packs `build/iVM.ipa` (`scripts/make-ipa.sh`) and uploads it as the `iVM` artifact. The three earlier runs did not contain an app: iLinux is a Linux binary, iVM’s other repository is an initramfs, and this one was a library.

The IPA is ad-hoc signed. iOS will not install that signature. On Windows, open it in Sideloadly and sign it with an Apple ID, then trust that Apple ID under Settings → General → VPN & Device Management. The installed app opens and shows the boot plan. It does not start a guest: the hypervisor Andarium uses is not in this repository, and the IPA does not contain a Linux kernel.
