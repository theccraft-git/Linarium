#!/bin/sh
# Static aarch64 boot ramdisk the Linux runtime embeds. Run on arm64 Linux.
set -eu
mkdir -p "$(dirname -- "$1")"
OUT=$(CDPATH= cd -- "$(dirname -- "$1")" && pwd)/$(basename -- "$1")
sudo apt-get update
sudo apt-get install -y busybox-static build-essential curl cpio gzip file xz-utils fakeroot
cd /tmp
curl -fsSL https://cdn.kernel.org/pub/linux/kernel/people/tytso/e2fsprogs/v1.47.2/e2fsprogs-1.47.2.tar.xz | tar xJ
cd e2fsprogs-1.47.2
./configure --disable-nls --disable-fuse2fs --disable-elf-shlibs --disable-defrag \
    --disable-debugfs --disable-imager --disable-uuidd \
    LDFLAGS="-static -Wl,-z,max-page-size=65536"
make -j"$(nproc)"
E=/tmp/e2fsprogs-1.47.2
R=/tmp/ivm-boot-base
rm -rf "$R"
mkdir -p "$R/bin" "$R/sbin" "$R/dev" "$R/newroot" "$R/proc" "$R/sys"
cp /bin/busybox "$R/bin/busybox"
for p in mke2fs e2fsck resize2fs dumpe2fs; do
    for d in misc e2fsck resize; do
        if [ -f "$E/$d/$p" ]; then
            cp "$E/$d/$p" "$R/sbin/$p"
            strip "$R/sbin/$p"
            break
        fi
    done
done
cd "$R"
for l in '[' cp echo mkdir mount printf sh sleep sync umount cat ls rm mv ln grep sed tr chmod mknod cut head; do
    ln -s busybox "bin/$l"
done
ln -s ../bin/busybox sbin/blkid
ln -s ../bin/busybox sbin/switch_root
ln -s mke2fs sbin/mkfs.ext4
printf '%s\n' '#!/bin/sh' 'echo "UML_BOOT_BASE_ERROR:no per-run /init follows the boot base"' 'exit 1' > init
chmod 755 init
# The runner cannot create real device nodes. fakeroot records them in the archive.
export OUT
fakeroot -- sh -c '
  mknod -m 600 dev/console c 5 1
  mknod -m 666 dev/null c 1 3
  find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 | gzip -9 -n > "$OUT"
'
ls -la "$OUT"
