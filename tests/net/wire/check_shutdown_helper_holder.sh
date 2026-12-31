#!/bin/sh
# check_shutdown_helper_holder.sh [FILE | ROOT]
#   The stored Shut Down Helper (config/pef/canonical/ShutdownHelper.pef) must contain the step that asks the network holder
#   to quit, last (quit_holder in source/copland/system/shutdown_helper.c). Without it the holder-asked-last repair does nothing
#   on a disk (2026-12-26: the stored file of batch 21 was built before that step and lacked it).
#   The shipping build has no debugger text and no symbol or traceback names, so the check is on the code itself:
#   quit_holder loads the creator 'TCPh' (0x54435068) as an immediate pair, `lis rD,0x5443` and `ori rD,rS,0x5068`, which
#   nothing else in the program does (the old file has no `lis ...,0x5443` at all). The PEF container keeps the code section
#   unpacked and word aligned, so the whole file is read as 32-bit big-endian words; the `ori` must follow the `lis`
#   within 16 words. Needs only od and awk. Exit 1 = the step is not in the file.
set -eu
arg=${1:-.}
if [ -d "$arg" ]; then f=$arg/config/pef/canonical/ShutdownHelper.pef; else f=$arg; fi
[ -f "$f" ] || { echo "FAIL  $f is missing"; exit 1; }
n=$(od -An -v -tx1 -w4 "$f" | tr -d ' ' | awk '
    /^3[cdef](00|20|40|60|80|a0|c0|e0)5443$/ { lis = NR; next }
    lis && NR - lis <= 16 && /^6[0-3][0-9a-f][0-9a-f]5068$/ { hit++; lis = 0 }
    END { print hit + 0 }')
if [ "$n" -ge 1 ]; then
    echo "PASS  $f: the holder step is in the code (lis 0x5443 / ori 0x5068, the creator 'TCPh', $n place(s))"
else
    echo "FAIL  $f: no 'TCPh' immediate pair (lis 0x5443 / ori 0x5068) in the code: the Shut Down Helper does not ask the network holder (quit_holder): rebuild it (config/pef/canonical/README.md)"
    exit 1
fi
