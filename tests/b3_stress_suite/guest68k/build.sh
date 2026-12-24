#!/usr/bin/env bash
# build.sh: assemble the CST-15 68K sources with GNU as for m68k. Outputs in build/cst68k/:
#   cst15_guarded.{code,lst}       -> listing of the code the Makefile puts into build/gen/m68k/cst15_guarded.h (k68_guarded)
#   CSTFaultHelper.bin             -> MacBinary II APPL/CSTF installed in Startup Items by run_cst.py
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
SRC=$ROOT/tests/b3_stress_suite/guest68k
OUT=$ROOT/build/cst68k
mkdir -p "$OUT"
# GNU as for m68k: the host's m68k-linux-gnu binutils when installed (Ubuntu: binutils-m68k-linux-gnu),
# otherwise the localhost/m68k-binutils:f40 podman image. Both give identical bytes (2026-12-01).
if command -v m68k-linux-gnu-as >/dev/null 2>&1; then RUN=(sh -c); else
  RUN=(podman run --rm --userns=keep-id --security-opt label=disable -v "$ROOT:$ROOT" -w "$OUT" localhost/m68k-binutils:f40 sh -c)
fi
for n in cst15_guarded cst15_fault_helper; do
  (cd "$OUT" && "${RUN[@]}" "
      m68k-linux-gnu-as -m68020 --register-prefix-optional -o $n.o '$SRC/$n.s' &&
      m68k-linux-gnu-ld -Ttext=0 -e _start -o $n.elf $n.o &&
      m68k-linux-gnu-objcopy -O binary -j .text $n.elf $n.code &&
      m68k-linux-gnu-objdump -d $n.elf > $n.lst")
done
cc -std=c99 -Wall -Wextra -O2 -o "$OUT/mk68kapp" "$ROOT/tools/mac68k/mk68kapp.c"
"$OUT/mk68kapp" "$OUT/cst15_fault_helper.code" "$OUT/CSTFaultHelper.bin" "CST Fault Helper" APPL CSTF
sha256sum "$OUT"/*.code "$OUT/CSTFaultHelper.bin"
