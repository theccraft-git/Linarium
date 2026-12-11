#!/bin/sh
# Build Andarium with the Linux runtime and the iLinux root, then pack an IPA.
# Run on an Apple silicon Mac after the arm64 guest artifacts exist.
set -eu
REPO=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BOOT_BASE=${IVM_BOOT_BASE:?}
ROOTFS=${IVM_ROOTFS:?}
IPA=${IVM_IPA:-$REPO/build/iVM.ipa}
mkdir -p "$(dirname "$IPA")"
IPA=$(CDPATH= cd -- "$(dirname "$IPA")" && pwd)/$(basename "$IPA")
# The image defaults to Xcode 27.1. Kernarium reads
# CMMotionManager.authorizationStatus, which the iOS 27.2 SDK declares.
if [ -d /Applications/Xcode_27.2.app ]; then
    sudo xcode-select -s /Applications/Xcode_27.2.app
fi
xcodebuild -version
SDK=$(xcrun --sdk iphoneos --show-sdk-version)
echo "iPhoneOS SDK $SDK"
major=${SDK%%.*}
minor=${SDK#*.}
minor=${minor%%.*}
if [ "$major" -lt 27 ] || { [ "$major" -eq 27 ] && [ "$minor" -lt 2 ]; }; then
    echo "This runner's iPhoneOS SDK is $SDK. Kernarium reads CMMotionManager.authorizationStatus, which the iOS 27.2 SDK declares." >&2
    exit 1
fi
B=$HOME/linarium-mnt
IMAGE=$HOME/LinariumBuild.sparsebundle
K=$B/Kernarium
L=$K/.build/logs

run() {
    name=$1
    shift
    tries=${RUN_TRIES:-1}
    mkdir -p "$L"
    attempt=1
    while [ "$attempt" -le "$tries" ]; do
        if "$@" >"$L/$name.log" 2>&1; then
            echo "$name ok"
            return 0
        fi
        echo "---- $name failed (attempt $attempt of $tries) ----" >&2
        if [ -f "$L/$name.log" ]; then
            grep -nE "error:|fatal error|No space left|Killed:|LLVM ERROR|stack dump|Command SwiftCompile" "$L/$name.log" | tail -n 80 >&2 || true
            echo "---- tail ----" >&2
            tail -n 40 "$L/$name.log" >&2 || true
        fi
        attempt=$((attempt + 1))
        [ "$attempt" -le "$tries" ] || break
        sleep $((attempt * 15))
    done
    exit 1
}

mkdir -p "$B"
if ! mount | grep -F " on ${B} " >/dev/null; then
    [ -e "$IMAGE" ] || hdiutil create -size 80g -type SPARSEBUNDLE \
        -fs "Case-sensitive APFS" -volname LinariumBuild "$IMAGE"
    hdiutil attach "$IMAGE" -nobrowse -mountpoint "$B"
fi

export HOMEBREW_NO_AUTO_UPDATE=1
brew install llvm lld cmake ninja meson pkgconf autoconf automake libtool gettext gperf groff zstd make python@3.13
LT=$(brew --prefix libtool)
GT=$(brew --prefix gettext)
PY=$(brew --prefix python@3.13)
mkdir -p "$B/host-bin"
ln -sfn "$LT/bin/glibtoolize" "$B/host-bin/libtoolize"
ln -sfn "$LT/bin/glibtool" "$B/host-bin/libtool"
export PATH="$B/host-bin:$PY/bin:$GT/bin:/opt/homebrew/bin:$PATH"
export ACLOCAL_PATH="$LT/share/aclocal:$GT/share/aclocal"
export UML_KERNEL_CC=/opt/homebrew/opt/llvm/bin/clang
export UML_KERNEL_LD="$(brew --prefix lld)/bin/ld.lld"
export UML_KERNEL_MAKE=/opt/homebrew/bin/gmake
OBJCOPY=/opt/homebrew/opt/llvm/bin/llvm-objcopy
xcodebuild -downloadComponent MetalToolchain

if [ ! -d "$K/.git" ]; then
    git clone --depth 1 https://github.com/imxieyi/Kernarium.git "$K"
fi
printf 'UML_KERNEL_SOURCE_DIR=%s/linux\n' "$B" > "$K/kernel/mainline-6.18/source-location.conf"

BASE_DIR=$K/.build/rootfs/starter-20260928-boot-base-r1
mkdir -p "$BASE_DIR" "$L"
cp "$BOOT_BASE" "$BASE_DIR/uml-boot-base-aarch64.cpio.gz"
python3 - "$K/tools/rootfs/boot-ramdisk/accepted-aarch64.env" "$BASE_DIR/uml-boot-base-aarch64.cpio.gz" <<'PY'
import hashlib, pathlib, sys
env, archive = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
data = archive.read_bytes()
text = env.read_text()
text = __import__("re").sub(r"^UML_BOOT_BASE_SIZE=.*$", f"UML_BOOT_BASE_SIZE={len(data)}", text, count=1, flags=__import__("re").M)
digest = hashlib.sha256(data).hexdigest()
text = __import__("re").sub(r"^UML_BOOT_BASE_SHA256=.*$", f"UML_BOOT_BASE_SHA256='{digest}'", text, count=1, flags=__import__("re").M)
env.write_text(text)
PY
python3 "$K/tools/rootfs/boot-ramdisk/verify_base.py" --architecture aarch64 \
    --archive "$BASE_DIR/uml-boot-base-aarch64.cpio.gz"

cd "$K"
run prepare-kernel dependencies/prepare.sh --product kernel-host-tools
run prepare-kernel-archives dependencies/prepare.sh \
    --archive-manifest dependencies/kernel-host-tools/archives.tsv \
    --cache .build/dependency-cache
run host-tools dependencies/build-kernel-host-tools.sh
run kernel-prepare kernel/mainline-6.18/scripts/prepare-source.sh
run kernel-linux kernel/mainline-6.18/build/build-kernel.sh --slice arm64 --build "$B/build-arm64"
run kernel-linux-publish kernel/mainline-6.18/build/publish-artifact.py \
    --source "$B/linux" --build "$B/build-arm64" \
    --output-root "$K/.build/kernel/artifacts" \
    --release-id order3-fix-a1 --objcopy "$OBJCOPY"
run kernel-android kernel/mainline-6.18/build/build-kernel.sh --product android --build "$B/build-android"
run kernel-android-publish kernel/mainline-6.18/build/publish-artifact.py \
    --source "$B/linux" --build "$B/build-android" --product android \
    --output-root "$K/.build/kernel/artifacts" \
    --release-id order3-fix-d1 --objcopy "$OBJCOPY"

python3 - "$K" <<'PY'
import json, pathlib, re, sys
root = pathlib.Path(sys.argv[1])
pairs = [
    ("mainline-6.18", "accepted-4k.env", "order3-fix-a1"),
    ("android-6.18", "accepted-android-4k.env", "order3-fix-d1"),
]
for family, env_name, release_id in pairs:
    artifact = root / f".build/kernel/artifacts/{family}-arm64-4k-{release_id}/kernel-artifact.json"
    release = json.loads(artifact.read_text())["release"]
    env = root / "kernel/mainline-6.18/artifacts" / env_name
    text = re.sub(r"^UML_KERNEL_ARTIFACT_RELEASE=.*$", f"UML_KERNEL_ARTIFACT_RELEASE='{release}'", env.read_text(), count=1, flags=re.M)
    env.write_text(text)
    print(f"{env_name} -> {release}")
PY

if [ ! -x "$B/venv/bin/python3" ]; then
    python3 -m venv "$B/venv"
    "$B/venv/bin/pip" install -q mako packaging pyyaml
fi
export PATH="$B/venv/bin:$PATH"

RUN_TRIES=6 run prepare-network dependencies/prepare.sh --product ios-network
RUN_TRIES=6 run prepare-gpu dependencies/prepare.sh --product apple-gpu-vulkan-experiment
run network dependencies/build-ios-network.sh --platform ios
run gpu dependencies/build-apple-gpu.sh --platform ios
run configure-linux cmake --preset kernarium-ios-device
run build-linux cmake --build --preset kernarium-ios-device
run configure-android cmake --preset kernarium-ios-device-android
run build-android cmake --build --preset kernarium-ios-device-android
run package Kernarium/scripts/package-ios-frameworks.sh --sdk device

python3 "$REPO/scripts/ipa/patch-andarium.py" "$K"
mkdir -p "$K/.build/andarium-system"
cp "$ROOTFS" "$K/.build/andarium-system/ivm-root.ext4"
# The app compile is what remains. The kernel trees and the two runtime
# build directories are already packaged into the frameworks.
rm -rf "$B/linux" "$B/build-linux" "$B/build-android" \
    "$K/.build/kernarium-runtime-ios-device" \
    "$K/.build/kernarium-runtime-ios-device-android-4k"
df -h "$B" / || true
defaults write com.apple.dt.Xcode IDEBuildOperationMaxNumberOfConcurrentCompileTasks -int 1

cd "$K/Andarium"
run xcodebuild xcodebuild -project Andarium.xcodeproj -scheme Andarium -configuration Release \
    -sdk iphoneos -destination 'generic/platform=iOS' -derivedDataPath "$B/DerivedData" \
    CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" DEVELOPMENT_TEAM="" \
    SWIFT_ENABLE_EXPLICIT_MODULES=NO COMPILER_INDEX_STORE_ENABLE=NO \
    build

APP=$B/DerivedData/Build/Products/Release-iphoneos/Andarium.app
[ -d "$APP" ] || { echo "missing $APP" >&2; exit 1; }
STAGE=$(mktemp -d)
mkdir -p "$STAGE/Payload"
cp -R "$APP" "$STAGE/Payload/"
if command -v codesign >/dev/null 2>&1; then
    codesign --force --sign - --timestamp=none "$STAGE/Payload/Andarium.app" || echo "ad-hoc signature was not applied"
fi
mkdir -p "$(dirname "$IPA")"
rm -f "$IPA"
(cd "$STAGE" && zip -r -y "$IPA" Payload)
cp "$K/Andarium/Config/Andarium.entitlements" "$(dirname "$IPA")/Linarium.entitlements"
echo "IPA: $IPA"
