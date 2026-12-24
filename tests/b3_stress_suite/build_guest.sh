#!/usr/bin/env bash
# Build the CST in-guest runner: C99/PPC601 objects -> one relocatable object -> PEF -> CFM app (MacBinary II).
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=build/cst
mkdir -p "$OUT"
# The 68K test routines guest/cst_bluebox.c includes, assembled into build/gen/m68k (68K toolchain, B4).
make --no-print-directory BUILD_DIR=build BUILD_TYPE=Release m68k-guest-headers
if command -v powerpc-linux-gnu-gcc >/dev/null 2>&1; then CC=powerpc-linux-gnu-gcc; LD=powerpc-linux-gnu-ld; ARCH=""; LDEMU=""
else CC=powerpc64-linux-gnu-gcc; LD=powerpc64-linux-gnu-ld; ARCH="-m32"; LDEMU="-m elf32ppc"; fi
CFLAGS="$ARCH -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables -O2 -std=c99 -Wall -Wextra -Werror -fno-asynchronous-unwind-tables -Ibuild/gen/m68k"
objs=()
for src in tests/b3_stress_suite/guest/*.c; do
  [ "$(basename "$src")" = "cst_hello.c" ] && continue
  obj="$OUT/$(basename "${src%.c}").ppc.o"
  $CC $CFLAGS -c "$src" -o "$obj"
  objs+=("$obj")
done
$LD $LDEMU -r "${objs[@]}" -o "$OUT/cst_runner.ppc.o"
# cst_hello.c is a standalone pipeline probe (its own entry CST_HelloMain, not the
# runner's), so the link above skips it on purpose. Build it on its own so the
# cst_hello manifest has an ELF for the ADR-0009 equivalence gate to compare
# (`make toolchain-eq`); without it a fresh tree self-skips that manifest.
$CC $CFLAGS -c tests/b3_stress_suite/guest/cst_hello.c -o "$OUT/cst_hello.ppc.o"
# elf2pef, mkcfmapp: the C99 ports (ADR-0009 Phase 2; elf2pef.py and make_cfm_app.py are their
# equivalence references, `make toolchain-eq`), built on demand.
ELF2PEF=${ELF2PEF:-build/Release/tools/host/elf2pef}
MKCFMAPP=${MKCFMAPP:-build/Release/tools/host/mkcfmapp}
[ -x "$ELF2PEF" ] && [ -x "$MKCFMAPP" ] || { cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/Release --target elf2pef mkcfmapp >/dev/null; }
"$ELF2PEF" tests/b3_stress_suite/manifests/cst_runner.json
"$MKCFMAPP" "$OUT/CSTRunner.pef" --name "CST Runner" --size-kb 6144 --out "$OUT/CSTRunner.bin"
