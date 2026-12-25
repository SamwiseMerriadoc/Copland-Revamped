#!/bin/sh
# Makes ../hfs_exchange_extents.h from hfs_exchange_extents.c and veneers.S. Needs powerpc64-linux-gnu binutils and
# gcc; only needed after a change of the sources (the header is committed).
set -eu
cd "$(dirname "$0")"
P=${PPC_PREFIX:-powerpc64-linux-gnu-}
T=$(mktemp -d)
F="-m32 -mbig-endian -mcpu=601 -msoft-float -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables -O2 -std=c99 -Wall -Wextra -Werror -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns -fno-stack-protector"
"${P}gcc" $F -c hfs_exchange_extents.c -o "$T/c.o"
"${P}gcc" -m32 -mbig-endian -c veneers.S -o "$T/v.o"
"${P}ld" -m elf32ppc -Ttext=0 -e 0 -o "$T/x.elf" "$T/c.o" "$T/v.o"
if "${P}size" -A "$T/x.elf" | grep -E '^\.(rodata|data|bss|got|sdata|sbss)' ; then
    echo "build.sh: the code has data" >&2
    exit 1
fi
"${P}objcopy" -O binary -j .text "$T/x.elf" "$T/x.bin"
{
    echo "/* Made by ppc/build.sh from ppc/hfs_exchange_extents.c and ppc/veneers.S; do not edit."
    echo " * compiler: $("${P}gcc" --version | head -n 1)"
    for f in hfs_exchange_extents.c veneers.S build.sh; do
        echo " * sha256 $f $(sha256sum "$f" | cut -c1-64)"
    done
    echo " */"
    "${P}nm" "$T/x.elf" | awk '$3 ~ /^(hfsxe_first|hfsxe_second|call_v_)/ {printf "#define HFSXE_AT_%s 0x%su\n", toupper($3), $1}' | sort
    n=$(($(stat -c %s "$T/x.bin") / 4))
    echo "#define HFSXE_WORDS ${n}u"
    echo "static const uint32_t hfsxe_words[HFSXE_WORDS] = {"
    od -An -v -tx4 --endian=big "$T/x.bin" | awk '{printf "   "; for (i = 1; i <= NF; i++) printf " 0x%su,", $i; printf "\n"}'
    echo "};"
} > ../hfs_exchange_extents.h
