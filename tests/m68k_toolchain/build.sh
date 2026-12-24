#!/bin/sh
# build.sh: assemble the runtime pieces of tools/mac68k/rt with rtprobe.S (GNU as for m68k; .S files are
# preprocessed with the host cc), link them flat at 0 with crt0 first, and wrap the code with
# tools/mac68k/mk68kapp.c. No 68K C compiler is used. Output: build/m68k_rt/RTProbe.bin (MacBinary II,
# APPL/RtPr), ready for `hcopy -m`.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=$ROOT/tests/m68k_toolchain
RT=$ROOT/tools/mac68k/rt
OUT=$ROOT/build/m68k_rt
P=${M68K_PREFIX:-m68k-linux-gnu-}
CC=${CC:-cc}
mkdir -p "$OUT"
for f in "$RT/crt0.S" "$SRC/rtprobe.S"; do
    n=$(basename "$f" .S)
    "$CC" -E -P -x assembler-with-cpp -I "$RT" "$f" -o "$OUT/$n.s"
    "${P}as" -m68020 --register-prefix-optional -I "$RT" -o "$OUT/$n.o" "$OUT/$n.s"
done
"${P}ld" -Ttext=0 -e _start --emit-relocs -o "$OUT/RTProbe.elf" "$OUT/crt0.o" "$OUT/rtprobe.o"
# The code is loaded anywhere: an absolute 32-bit address would be a bug. (a5_globals_bytes is a number.)
if "${P}objdump" -r "$OUT/RTProbe.elf" | grep 'R_68K_32 ' | grep -qv ' a5_globals_bytes$'; then
    echo "build.sh: the program has absolute addresses; it must be position-independent" >&2
    exit 1
fi
"${P}objcopy" -O binary -j .text "$OUT/RTProbe.elf" "$OUT/RTProbe.code"
"${P}objdump" -d "$OUT/RTProbe.elf" > "$OUT/RTProbe.lst"
"$CC" -std=c99 -Wall -Wextra -O2 -o "$OUT/mk68kapp" "$ROOT/tools/mac68k/mk68kapp.c"
"$OUT/mk68kapp" "$OUT/RTProbe.code" "$OUT/RTProbe.bin" "M68K RT Probe" APPL RtPr 4096
sha256sum "$OUT/RTProbe.code" "$OUT/RTProbe.bin"
