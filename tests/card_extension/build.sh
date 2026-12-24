#!/bin/sh
# build.sh [make_card_file options...]: assemble card_ext.s (and its failing variant), build make_card_file
# and write build/card_extension/CardExtension.bin and CardExtensionFails.bin (MacBinary II, for the
# Extensions folder: hcopy -m). Needs GNU m68k binutils and a host build in build/Release.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=$ROOT/tests/card_extension
OUT=$ROOT/build/card_extension
P=${M68K_PREFIX:-m68k-linux-gnu-}
CC=${CC:-cc}
mkdir -p "$OUT"
"${P}as" -m68020 --register-prefix-optional -o "$OUT/card_ext.o" "$SRC/card_ext.s"
"${P}as" -m68020 --register-prefix-optional --defsym FAILS=1 -o "$OUT/card_ext_fails.o" "$SRC/card_ext.s"
for n in card_ext card_ext_fails; do
    if "${P}objdump" -r "$OUT/$n.o" | grep -q 'R_68K_'; then
        echo "build.sh: $n has relocations; it must be position-independent" >&2
        exit 1
    fi
    "${P}objcopy" -O binary -j .text "$OUT/$n.o" "$OUT/$n.code"
done
LIB=$(find "$ROOT/build/Release" -name 'libcoplandhost.a' | head -1)
"$CC" -std=c99 -Wall -Wextra -Werror -O2 -I"$ROOT/tools/host/libcoplandhost/include" \
    -o "$OUT/make_card_file" "$SRC/make_card_file.c" "$LIB"
"$OUT/make_card_file" "$OUT/card_ext.code" "$OUT/CardExtension.bin" "$@"
"$OUT/make_card_file" "$OUT/card_ext_fails.code" "$OUT/CardExtensionFails.bin" "$@"
