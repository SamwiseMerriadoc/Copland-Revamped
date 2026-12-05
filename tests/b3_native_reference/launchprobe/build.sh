#!/usr/bin/env bash
# build.sh: assemble LaunchProbe.s (GNU as for m68k, run in the localhost/m68k-binutils:f40 podman image:
# Fedora 40 + binutils-m68k-linux-gnu) and package it with tools/mac68k/mk68kapp.c.
# Output: build/launchprobe/LaunchProbe.bin (MacBinary II, APPL/LnPr), ready for `hcopy -m`.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
SRC=$ROOT/tests/b3_native_reference/launchprobe
OUT=$ROOT/build/launchprobe
mkdir -p "$OUT"
podman run --rm --userns=keep-id --security-opt label=disable -v "$ROOT:$ROOT" -w "$OUT" \
  localhost/m68k-binutils:f40 sh -c "
    m68k-linux-gnu-as -m68040 --register-prefix-optional -o LaunchProbe.o '$SRC/LaunchProbe.s' &&
    m68k-linux-gnu-ld -Ttext=0 -e _start -o LaunchProbe.elf LaunchProbe.o &&
    m68k-linux-gnu-objcopy -O binary -j .text LaunchProbe.elf LaunchProbe.code &&
    m68k-linux-gnu-objdump -d LaunchProbe.elf > LaunchProbe.lst"
cc -std=c99 -Wall -Wextra -O2 -o "$OUT/mk68kapp" "$ROOT/tools/mac68k/mk68kapp.c"
"$OUT/mk68kapp" "$OUT/LaunchProbe.code" "$OUT/LaunchProbe.bin" "LaunchProbe" APPL LnPr 8192
sha256sum "$OUT/LaunchProbe.code" "$OUT/LaunchProbe.bin"
