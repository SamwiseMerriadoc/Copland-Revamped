#!/bin/sh
# Works out the calling rules of the developer kit's libraries from Apple's headers (tools/host/sdkrules).
#
#   make_rules.sh KITDIR [SDKRULES [CC]]
#
# Run it from the repository's root, after sdk/apple holds the headers (sdk/apple/README.md) and KITDIR the
# kit lists (make_kits.sh). Writes KITDIR/headers.rules, which sdkbuild reads with the lists, and
# KITDIR/headers.norule (calls that the headers do not declare). Both hold Apple's names in bulk: local only.
set -eu
[ $# -ge 1 ] || { echo "usage: make_rules.sh KITDIR [SDKRULES [CC]]" >&2; exit 2; }
kits=$1
sdkrules=${2:-build/Release/tools/host/sdkrules}
cc=${3:-powerpc64-linux-gnu-gcc}
libraries="Kernel Synchronization Timing MemAllocators"
headers="Kernel.h Synchronization.h Timing.h MemAllocators.h"
[ -f sdk/apple/copland/Kernel.h ] || { echo "make_rules.sh: Apple's headers are not in sdk/apple/copland" >&2; exit 1; }
flags="-m32 -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13
    -fno-pic -ffreestanding -std=c99 -Wno-multichar -DBUILDING_PREEMPTIVE_CODE=1 -include sdk/compat.h
    -isystem sdk/include -isystem sdk/apple/copland -isystem sdk/apple/som"
work=$kits/rules_work
mkdir -p "$work"
include=""
: > "$work/headers.c"
for h in $headers; do
    echo "#include <$h>" >> "$work/headers.c"
    include="$include --include $h"
done
# shellcheck disable=SC2086  # flags and include are lists of words
"$cc" $flags -aux-info "$work/prototypes.txt" -c "$work/headers.c" -o "$work/headers.o"
# shellcheck disable=SC2086
"$sdkrules" probe --aux "$work/prototypes.txt" $include --out "$work/probe.c"
# shellcheck disable=SC2086
"$cc" $flags -c "$work/probe.c" -o "$work/probe.o"
set --
for l in $libraries; do set -- "$@" --library "$l"; done
"$sdkrules" rules --probe "$work/probe.o" --kit "$kits/server.kit" --kit "$kits/application.kit" "$@" \
    --out "$kits/headers.rules" --missing "$kits/headers.norule"
