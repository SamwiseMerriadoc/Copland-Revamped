#!/usr/bin/env bash
# Build the program launch probe (ADR-0009 Phase 5): the CST in-guest runtime with launch_probe.c in place
# of cst_suite.c -> PEF -> CFM app. Output: build/launch_probe/LaunchProbe.bin.
# To run it use tests/launch_probe/run_launch_probe.sh <machine>.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=build/launch_probe
mkdir -p "$OUT"
# The 68K test routines guest/cst_bluebox.c includes, assembled into build/gen/m68k (68K toolchain, B4).
make --no-print-directory BUILD_DIR=build BUILD_TYPE=Release m68k-guest-headers
if command -v powerpc-linux-gnu-gcc >/dev/null 2>&1; then CC=powerpc-linux-gnu-gcc; LD=powerpc-linux-gnu-ld; ARCH=""; LDEMU=""
else CC=powerpc64-linux-gnu-gcc; LD=powerpc64-linux-gnu-ld; ARCH="-m32"; LDEMU="-m elf32ppc"; fi
CFLAGS="$ARCH -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables -O2 -std=c99 -Wall -Wextra -Werror -fno-asynchronous-unwind-tables -Ibuild/gen/m68k"
objs=()
for src in tests/b3_stress_suite/guest/*.c tests/launch_probe/launch_probe.c; do
  case "$(basename "$src")" in cst_hello.c|cst_suite.c) continue ;; esac
  obj="$OUT/$(basename "${src%.c}").ppc.o"
  $CC $CFLAGS -c "$src" -o "$obj"
  objs+=("$obj")
done
$LD $LDEMU -r "${objs[@]}" -o "$OUT/launch_probe_all.ppc.o"
# elf2pef, mkcfmapp: the C99 tools (ADR-0009 Phase 2), built on demand.
ELF2PEF=${ELF2PEF:-build/Release/tools/host/elf2pef}
MKCFMAPP=${MKCFMAPP:-build/Release/tools/host/mkcfmapp}
[ -x "$ELF2PEF" ] && [ -x "$MKCFMAPP" ] || { cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/Release --target elf2pef mkcfmapp >/dev/null; }
"$ELF2PEF" tests/launch_probe/launch_probe.json
"$MKCFMAPP" "$OUT/LaunchProbe.pef" --name "CST Runner" --size-kb 6144 --out "$OUT/LaunchProbe.bin"
