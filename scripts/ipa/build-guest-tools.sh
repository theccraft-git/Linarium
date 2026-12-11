#!/bin/sh
# ikernel and fwprep for the guest root. Run on arm64 Linux.
#   build-guest-tools.sh IDROID ILINUX OUT
set -eu
IDROID=$(CDPATH= cd -- "$1" && pwd)
ILINUX=$(CDPATH= cd -- "$2" && pwd)
OUT=$(CDPATH= cd -- "$(dirname -- "$3")" && pwd)/$(basename -- "$3")
SRC=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
sudo apt-get update
sudo apt-get install -y build-essential golang-go ca-certificates python3
mkdir -p "$OUT"
python3 - "$IDROID/kernel/hostlink.cpp" "$SRC/ilinux_scanout.inc" <<'PY'
import pathlib, sys
path, inc = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]).read_text(encoding="utf-8")
text = path.read_text(encoding="utf-8")
if "ILINUX_SCANOUT" not in text:
    needle = '#include "log.h"\n'
    if needle not in text:
        raise SystemExit("hostlink.cpp: no log.h include")
    text = text.replace(needle, needle + '#include "ivm_scanout.h"\n', 1)
    anchor = "}  // namespace\n\nint audio_open(bool cloexec) {"
    if anchor not in text:
        raise SystemExit("hostlink.cpp: no audio_open anchor")
    text = text.replace(anchor, inc.rstrip() + "\n\n" + anchor, 1)
    old = "void changed(bool shown_by_host) {\n  if (g_port <= 0) return;\n  start();\n"
    new = "void changed(bool shown_by_host) {\n  ivm_arm();\n  if (g_port > 0) start();\n  if (g_port <= 0 && !g_ivm) return;\n"
    if old not in text:
        raise SystemExit("hostlink.cpp: changed() is not the expected function")
    text = text.replace(old, new, 1)
    path.write_text(text, encoding="utf-8")
    print("patched hostlink.cpp")
else:
    print("hostlink.cpp already publishes the scanout")
PY
SRCS="
kernel/main.cpp kernel/log.cpp kernel/darwin.cpp kernel/vm.cpp kernel/loader.cpp
kernel/commpage.cpp kernel/path.cpp kernel/identity.cpp kernel/signals.cpp
kernel/isa_compat.cpp kernel/entry.S kernel/trap.cpp kernel/bsd.cpp kernel/bsd_fd.cpp
kernel/bsd_sysctl.cpp kernel/bsd_proc.cpp kernel/bsd_fs.cpp kernel/bsd_net.cpp
kernel/bsd_misc.cpp kernel/codesign.cpp kernel/mach.cpp kernel/mig.cpp kernel/ipc.cpp
kernel/iosurface.cpp kernel/gpu.cpp kernel/shm.cpp kernel/proc.cpp kernel/memobj.cpp
kernel/iokit.cpp kernel/battery.cpp kernel/hostlink.cpp kernel/threads.cpp kernel/kevent.cpp
"
set --
for s in $SRCS; do
    set -- "$@" "$IDROID/$s"
done
gcc -c -std=c11 -O2 -D_POSIX_C_SOURCE=200809L -I"$ILINUX/scanout" \
    -o "$OUT/ivm_scanout.o" "$ILINUX/scanout/ivm_scanout.c"
g++ -static -O2 -std=c++20 -fno-exceptions -fno-rtti -fno-stack-protector \
    -Wno-unused-parameter -pthread \
    -I"$IDROID/kernel" -I"$ILINUX/scanout" \
    -Wl,-z,max-page-size=65536 \
    -o "$OUT/ikernel" "$@" "$OUT/ivm_scanout.o" -pthread
export GOTOOLCHAIN=auto
export GOPROXY=https://proxy.golang.org,direct
export CGO_ENABLED=1
(cd "$IDROID/tools/fwprep" && go build -trimpath -ldflags "-s -w -linkmode external -extldflags '-static -Wl,-z,max-page-size=65536'" -o "$OUT/fwprep" .)
echo "guest tools: $OUT"
