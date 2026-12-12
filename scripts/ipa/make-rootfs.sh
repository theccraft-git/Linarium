#!/bin/sh
# ext4 root the Linux guest mounts. /sbin/init starts iLinux. Run on arm64 Linux.
#   make-rootfs.sh ILINUX OUT TOOLS
# TOOLS holds ikernel and fwprep from build-guest-tools.sh.
set -eu
ILINUX=$(CDPATH= cd -- "$1" && pwd)
mkdir -p "$(dirname -- "$2")"
OUT=$(CDPATH= cd -- "$(dirname -- "$2")" && pwd)/$(basename -- "$2")
TOOLS=$(CDPATH= cd -- "$3" && pwd)
sudo apt-get update
sudo apt-get install -y build-essential e2fsprogs libmbedtls-dev zlib1g-dev ca-certificates
SRC=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
LINK="-static -Wl,-z,max-page-size=65536"
gcc $LINK -O2 -o "$WORK/init" "$SRC/guest-init.c" "$SRC/progress_bar.c"
gcc $LINK -O2 -o "$WORK/fetch-firmware" "$SRC/fetch-firmware.c" "$SRC/progress_bar.c" -lmbedtls -lmbedx509 -lmbedcrypto -lz
gcc $LINK -std=c11 -Wall -Wextra -O2 -I"$ILINUX/scanout" -D_POSIX_C_SOURCE=200809L \
    -o "$WORK/ilinux" \
    "$ILINUX/src/ilinux.c" "$ILINUX/src/present.c" "$ILINUX/src/battery.c" \
    "$ILINUX/src/evdev.c" "$ILINUX/scanout/ivm_scanout.c" \
    -pthread
ROOT=$WORK/tree
mkdir -p "$ROOT/sbin" "$ROOT/usr/bin" "$ROOT/var/ivm/root" "$ROOT/etc/ssl/certs"
cp "$WORK/init" "$ROOT/sbin/init"
cp "$WORK/ilinux" "$ROOT/usr/bin/ilinux"
cp "$WORK/fetch-firmware" "$ROOT/usr/bin/fetch-firmware"
cp "$TOOLS/ikernel" "$ROOT/usr/bin/ikernel"
cp "$TOOLS/fwprep" "$ROOT/usr/bin/fwprep"
cp /etc/ssl/certs/ca-certificates.crt "$ROOT/etc/ssl/certs/ca-certificates.crt"
chmod 755 "$ROOT/sbin/init" "$ROOT/usr/bin/ilinux" "$ROOT/usr/bin/fetch-firmware" \
    "$ROOT/usr/bin/ikernel" "$ROOT/usr/bin/fwprep"
mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
mkfs.ext4 -F -L ivm -d "$ROOT" "$OUT" 256M
ls -la "$OUT"
