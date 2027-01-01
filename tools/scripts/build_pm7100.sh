#!/bin/sh
# build_pm7100.sh — make the Power Macintosh 7100/80 disk image from a pm7500 Copland image.
#
#   build_pm7100.sh <pm7500 image> <Mac OS 7.5.5 disk image> <out image>
#
# The two inputs are only read. The image is built in a temporary folder beside <out image> and moved into
# place when it is complete; an existing <out image> is replaced then, unless it is one of the inputs.
# The work is done by tools/host/pm7100disk (what it changes and why: its README.md). Build it first
# (`make build`), or set PM7100DISK to the program.
set -eu

die() {
    echo "build_pm7100: $*" >&2
    exit 1
}

if [ "$#" -ne 3 ]; then
    echo "usage: build_pm7100.sh <pm7500 image> <Mac OS 7.5.5 disk image> <out image>" >&2
    exit 2
fi
golden=$1
system755=$2
out=$3

root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
tool=${PM7100DISK:-$root/build/Release/tools/host/pm7100disk}
[ -x "$tool" ] || die "the program pm7100disk is not there: $tool (run 'make build', or set PM7100DISK)"

for f in "$golden" "$system755"; do
    [ -f "$f" ] && [ -r "$f" ] || die "cannot read the input $f"
done
[ -n "$out" ] || die "the name of the output image is empty"
[ ! -d "$out" ] || die "$out is a folder"
for f in "$golden" "$system755"; do
    # -ef: the same file, by another name or through a link
    [ ! "$out" -ef "$f" ] || die "$out is an input; name another output image"
done
outdir=$(dirname -- "$out")
[ -d "$outdir" ] || die "the folder $outdir does not exist"

tmp=$(mktemp -d "$outdir/.pm7100.XXXXXX") || die "cannot make a temporary folder in $outdir"
trap 'rm -rf -- "$tmp"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP

"$tool" "$golden" "$system755" "$tmp/out.img" >/dev/null || die "no image was made"
mv -f -- "$tmp/out.img" "$out"
echo "build_pm7100: wrote $out"
