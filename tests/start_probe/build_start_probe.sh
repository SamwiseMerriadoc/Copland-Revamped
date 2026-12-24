#!/usr/bin/env bash
# Build the Start library's test programs: build/start_probe/StartProbe.bin ("Start Probe") and DiskProbe.bin
# ("Disk Probe"), MacBinary. They need build/pef/Start.pef on the disk in place of D11E4's Start library (data fork; 'cfrg' stays).
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=build/start_probe
mkdir -p "$OUT"
if command -v powerpc-linux-gnu-gcc >/dev/null 2>&1; then CC=powerpc-linux-gnu-gcc; ARCH=""
else CC=powerpc64-linux-gnu-gcc; ARCH="-m32"; fi
CFLAGS="$ARCH -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables -O2 -std=c99 -Wall -Wextra -Werror \
 -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns -Iinclude/copland"
ELF2PEF=${ELF2PEF:-build/Release/tools/host/elf2pef}
MKCFMAPP=${MKCFMAPP:-build/Release/tools/host/mkcfmapp}
[ -x "$ELF2PEF" ] && [ -x "$MKCFMAPP" ] || { cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/Release --target elf2pef mkcfmapp >/dev/null; }
$CC $CFLAGS -c tests/start_probe/start_probe.c -o "$OUT/start_probe.ppc.o"
"$ELF2PEF" tests/start_probe/start_probe.json
"$MKCFMAPP" "$OUT/StartProbe.pef" --name "Start Probe" --creator StPr --size-kb 512 --out "$OUT/StartProbe.bin"
$CC $CFLAGS -c tests/start_probe/disk_probe.c -o "$OUT/disk_probe.ppc.o"
"$ELF2PEF" tests/start_probe/disk_probe.json
"$MKCFMAPP" "$OUT/DiskProbe.pef" --name "Disk Probe" --creator StPr --size-kb 512 --out "$OUT/DiskProbe.bin"
