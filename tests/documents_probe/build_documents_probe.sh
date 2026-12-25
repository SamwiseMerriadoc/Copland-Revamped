#!/usr/bin/env bash
# Build "Documents Probe" (build/documents_probe/DocumentsProbe.bin, MacBinary): put it into Startup Items of a
# copy of an image to see the folder an open dialog starts in.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=build/documents_probe
mkdir -p "$OUT"
if command -v powerpc-linux-gnu-gcc >/dev/null 2>&1; then CC=powerpc-linux-gnu-gcc; ARCH=""
else CC=powerpc64-linux-gnu-gcc; ARCH="-m32"; fi
CFLAGS="$ARCH -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables -O2 -std=c99 -Wall -Wextra -Werror \
 -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns"
ELF2PEF=${ELF2PEF:-build/Release/tools/host/elf2pef}
MKCFMAPP=${MKCFMAPP:-build/Release/tools/host/mkcfmapp}
$CC $CFLAGS -c tests/documents_probe/documents_probe.c -o "$OUT/documents_probe.ppc.o"
"$ELF2PEF" tests/documents_probe/documents_probe.json
"$MKCFMAPP" "$OUT/DocumentsProbe.pef" --name "Documents Probe" --creator DcPr --size-kb 512 --out "$OUT/DocumentsProbe.bin"
