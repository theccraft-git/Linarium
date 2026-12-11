#!/bin/sh
# ext4 root the Linux guest mounts. /sbin/init starts iLinux. Run on arm64 Linux.
set -eu
ILINUX=$(CDPATH= cd -- "$1" && pwd)
mkdir -p "$(dirname -- "$2")"
OUT=$(CDPATH= cd -- "$(dirname -- "$2")" && pwd)/$(basename -- "$2")
sudo apt-get update
sudo apt-get install -y build-essential e2fsprogs
SRC=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
gcc -static -O2 -o "$WORK/init" "$SRC/guest-init.c"
gcc -static -std=c11 -Wall -Wextra -O2 -I"$ILINUX/scanout" -D_POSIX_C_SOURCE=200809L \
    -o "$WORK/ilinux" \
    "$ILINUX/src/ilinux.c" "$ILINUX/src/present.c" "$ILINUX/src/battery.c" \
    "$ILINUX/src/evdev.c" "$ILINUX/scanout/ivm_scanout.c" \
    -pthread
ROOT=$WORK/tree
mkdir -p "$ROOT/sbin" "$ROOT/usr/bin" "$ROOT/var/ivm/root"
cp "$WORK/init" "$ROOT/sbin/init"
cp "$WORK/ilinux" "$ROOT/usr/bin/ilinux"
chmod 755 "$ROOT/sbin/init" "$ROOT/usr/bin/ilinux"
mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
mkfs.ext4 -F -L ivm -d "$ROOT" "$OUT" 64M
ls -la "$OUT"
