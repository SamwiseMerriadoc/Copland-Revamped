#!/bin/sh
# Extra check of the PC disk core against other people's tools, where they are installed: images made by
# mkfs.vfat + mtools and by genisoimage are turned into HFS volumes by pcvdump, and hfsutils copies the files
# back out; Apple's fsck.hfs checks each volume where present. Exit 77 when a needed tool is missing (the test is then reported as skipped).
#   test_pc_volume_external.sh PCVDUMP WORKDIR
set -eu
pcvdump=$1
work=$2
for t in hmount hcopy humount mkfs.vfat mcopy mmd cmp; do
    command -v "$t" >/dev/null 2>&1 || { echo "SKIP: $t is not installed"; exit 77; }
done
rm -rf "$work"
mkdir -p "$work/tree/Sub" "$work/home"
HOME=$work/home # hfsutils keeps its state there
export HOME
cd "$work"
printf 'hello\n' > tree/HELLO.TXT
printf 'a long name\n' > "tree/A file with a long name.txt"
i=0
while [ $i -lt 3000 ]; do echo "line $i of a larger file"; i=$((i + 1)); done > tree/Sub/large.dat
: > tree/empty.bin

compare() { # image
    "$pcvdump" "$1" "$1.hfs"
    if command -v fsck.hfs >/dev/null 2>&1; then # Apple's checker (hfsplus-tools)
        fsck.hfs -fn "$1.hfs" >fsck.log 2>&1 && grep -q 'appears to be OK' fsck.log ||
            { cat fsck.log; echo "FAIL: $1: fsck.hfs"; exit 1; }
    fi
    hmount "$1.hfs" >/dev/null
    for f in HELLO.TXT "A file with a long name.txt" Sub/large.dat empty.bin; do
        hfs=:$(printf '%s' "$f" | tr / :)
        rm -f out
        hcopy -r "$hfs" out
        cmp "tree/$f" out || { echo "FAIL: $1: $f differs"; humount; exit 1; }
    done
    humount >/dev/null
    echo "PASS: $1"
}

for bits in 12 16 32; do
    case $bits in
        12) kb=2048; spc=2 ;;
        16) kb=16384; spc=2 ;;
        32) kb=40960; spc=1 ;;
    esac
    mkfs.vfat -C -F $bits -s $spc -n TOOLDISK f$bits.img $kb >/dev/null
    MTOOLS_SKIP_CHECK=1 mcopy -s -i f$bits.img tree/* ::/
    compare f$bits.img
done
if command -v genisoimage >/dev/null 2>&1; then
    genisoimage -quiet -J -r -V TOOLCD -o cd.iso tree
    compare cd.iso
else
    echo "SKIP: genisoimage is not installed"
fi
