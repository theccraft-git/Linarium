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

## The app

The installable app is Andarium. Start still opens the same session. The boot loads Kernarium's Linux runtime (`kernarium_runtime_loader_select(0)`, framework `KRuntime_6_18_4K`) and an ext4 root whose `/sbin/init` is iLinux. The kernel is the one that runtime framework carries. The Android system image is not in the bundle.

`scripts/ipa/build-macos.sh` clones Kernarium, builds that runtime, and packs the IPA. GitHub Actions does it: the `Guest root` job builds the boot ramdisk and the iLinux root on arm64 Linux, and the `IPA` job builds the app on the `xcode-27` runner with Xcode 27.2. Kernarium's display and motion code compile against that iOS 27.2 SDK. That job takes a long time.

## Install

Download the `iVM` artifact (`iVM.ipa` and `Linarium.entitlements`). On Windows, open the IPA in Sideloadly, sign it with the same Apple ID you use for Andarium, and include `Linarium.entitlements` (increased memory limit and extended virtual addressing). Then trust that Apple ID under Settings → General → VPN & Device Management.

The home screen name is Linarium. Start boots the Linux kernel and iLinux. iLinux looks for an iOS root at `/var/ivm/root/sbin/launchd` and for `/usr/bin/ikernel`. This root has iLinux and does not yet have that iOS root, so the guest stays up and iOS itself does not appear until those files are in the image.
