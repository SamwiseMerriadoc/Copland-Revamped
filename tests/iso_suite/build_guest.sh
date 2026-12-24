#!/usr/bin/env bash
# Build the ISO Runner (B4 isolation proof, ISO-1..ISO-6): the CST in-guest runtime with the ISO suite
# in place of cst_suite.c -> PEF -> CFM program. Output: $ISO_OUT (default build/iso)/ISORunner.bin. No CST file changes.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=${ISO_OUT:-build/iso}   # another directory keeps a runner that runs in progress still start from
CST=tests/b3_stress_suite/guest
mkdir -p "$OUT"
# The 68K test routines cst_bluebox.c includes, assembled into build/gen/m68k (68K toolchain, B4).
make --no-print-directory BUILD_DIR=build BUILD_TYPE=Release m68k-guest-headers
if command -v powerpc-linux-gnu-gcc >/dev/null 2>&1; then CC=powerpc-linux-gnu-gcc; LD=powerpc-linux-gnu-ld; ARCH=""; LDEMU=""
else CC=powerpc64-linux-gnu-gcc; LD=powerpc64-linux-gnu-ld; ARCH="-m32"; LDEMU="-m elf32ppc"; fi
CFLAGS="$ARCH -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables -O2 -std=c99 -Wall -Wextra -Werror -fno-asynchronous-unwind-tables \
 -I$CST -Itests/iso_suite/guest -Ibuild/gen/m68k"
objs=()
for src in "$CST"/*.c tests/iso_suite/guest/*.c; do
  # cst_suite.c is replaced by iso_main.c; cst_bluebox.c is compiled inside iso_68k.c
  case "$(basename "$src")" in cst_hello.c|cst_suite.c|cst_bluebox.c) continue ;; esac
  obj="$OUT/$(basename "${src%.c}").ppc.o"
  $CC $CFLAGS -c "$src" -o "$obj"
  objs+=("$obj")
done
$LD $LDEMU -r "${objs[@]}" -o "$OUT/iso_runner.ppc.o"
ELF2PEF=${ELF2PEF:-build/Release/tools/host/elf2pef}
MKCFMAPP=${MKCFMAPP:-build/Release/tools/host/mkcfmapp}
[ -x "$ELF2PEF" ] && [ -x "$MKCFMAPP" ] || { cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/Release --target elf2pef mkcfmapp >/dev/null; }
sed "s|build/iso/|$OUT/|g" tests/iso_suite/iso_runner.json > "$OUT/iso_runner.json"
"$ELF2PEF" "$OUT/iso_runner.json"
"$MKCFMAPP" "$OUT/ISORunner.pef" --name "ISO Runner" --size-kb 6144 --out "$OUT/ISORunner.bin"
