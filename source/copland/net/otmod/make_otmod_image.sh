#!/bin/sh
# make_otmod_image.sh - make the scratch pm7500 disk for the FIRST LIVE SLICE of the Open Transport TCP/IP glue (OTModl$tcp/udp/rawip,
# source/copland/net/otmod). Same method as source/copland/nettest/make_nettest_image.sh (POSIX sh + hfsutils + dd/cmp/sha256sum + the
# project's hfsinject; no Python):
#   1. copies the SOURCE image (default: the NEW pm7500 golden assets/disk-images/copland_b3_piedmont_256mb_pm7500.img) to OUT (default
#      build/net_work/otmod/pm7500_otmod_loop.img). The source is only read (Rule 15); the script refuses OUT == SOURCE, any OUT inside
#      assets/disk-images, b15_staged or ghidra/bin, and any OUT that is not inside a "net_work" folder unless --force-out.
#   2. extracts the data fork of "Mac OS Folder:System Libraries:OpenTransportLib" and checks its size (630,782 B) and SHA-256;
#   3. checks bytes 18488..18511 = "OTATalkConfiguratorLib" + two NULs and changes them to "OTNetConfiguratorLib" + two NULs (loop mode);
#   4. writes the fork back with hfsinject (data fork only) and reads it back;
#   5. adds OTNetConfiguratorLib (v4: claims tcp/udp/rawip/nettest), OTModl$tcp, OTModl$udp, OTModl$rawip ('shlb' MacBinary files from
#      otmod.mk) to "Mac OS Folder:System Libraries", and NetLoop (an APPL) at the ROOT of the boot volume (":NetLoop"), started by the
#      harness with `--open-by-name netloop` (Finder type-select + Cmd+O);
#   6. prints a summary and the SHA-256 of source (before/after) and result.
# It never starts an emulator.
#
# Modes (--mode):
#   loop         (default) as above: OpenTransportLib patched + the four libraries + NetLoop.
#   control      negative control: the same files, OpenTransportLib NOT patched (default out pm7500_otmod_control.img). Expected: no
#                "NETTEST:"/"OTMOD:" line at all; NetLoop reports its OTOpenEndpoint failure.
#   loop-lowmem  as loop, with the modules built with PROFILE=lowmem (bins from build/otmod_lowmem; default out pm7500_otmod_lowmem.img): the
#                fallback if the 137 KB fragments do not load.
# ROUND 3: --machine pm7500|pmg3dt|pm7100 (default pm7500) picks the golden (pm7500: ..._pm7500.img, pmg3dt: ..._gossamer.img, pm7100: ..._pm7100.img; the 7100 image is
# 268500992 bytes, the others 268435456) and the default output name <machine>_otmod_<mode>.img; the OpenTransportLib fork (630,782 B, same SHA-256 on all
# three, patch offset 18488) is verified per machine before anything is written. NetQuit (quits without closing) is added next to NetLoop.
# usage: make_otmod_image.sh [--machine pm7500|pmg3dt|pm7100] [--mode loop|control|loop-lowmem] [--src IMG] [--out IMG] [--bins DIR] [--hfsinject PATH] [--force-out]
set -eu

here=$(cd "$(dirname "$0")" && pwd -P)
root=$(cd "$here/../../../.." && pwd -P)               # the repository / worktree root
bw=$(cd "$root/.." && pwd -P)                         # .../copland-os/build
machine=pm7500
src_given=0

bins="$root/build/otmod"
bins_given=0
inject="$root/build/Release/tools/host/hfsinject"
force=0
mode=loop
out_given=0
usage() { echo "usage: $0 [--machine pm7500|pmg3dt|pm7100] [--mode loop|control|loop-lowmem] [--src IMG] [--out IMG] [--bins DIR] [--hfsinject PATH] [--force-out]" >&2; exit 2; }
while [ $# -gt 0 ]; do
    case $1 in
        --machine) [ $# -ge 2 ] || usage; machine=$2; shift 2 ;;
        --src) [ $# -ge 2 ] || usage; src=$2; src_given=1; shift 2 ;;
        --out) [ $# -ge 2 ] || usage; out=$2; out_given=1; shift 2 ;;
        --mode) [ $# -ge 2 ] || usage; mode=$2; shift 2 ;;
        --bins) [ $# -ge 2 ] || usage; bins=$2; bins_given=1; shift 2 ;;
        --hfsinject) [ $# -ge 2 ] || usage; inject=$2; shift 2 ;;
        --force-out) force=1; shift ;;
        *) usage ;;
    esac
done

case $machine in
    pm7500) gname=pm7500; want_img_size=268435456 ;;
    pmg3dt) gname=gossamer; want_img_size=268435456 ;;
    pm7100) gname=pm7100; want_img_size=268500992 ;;
    *) usage ;;
esac
[ "$src_given" = 1 ] || src="$bw/../assets/disk-images/copland_b3_piedmont_256mb_$gname.img"
[ "$out_given" = 1 ] || out="$bw/net_work/otmod/${machine}_otmod_loop.img"
case $mode in
    loop) ;;
    control) [ "$out_given" = 1 ] || out="$bw/net_work/otmod/${machine}_otmod_control.img" ;;
    loop-lowmem) [ "$out_given" = 1 ] || out="$bw/net_work/otmod/${machine}_otmod_lowmem.img"
                 [ "$bins_given" = 1 ] || bins="$root/build/otmod_lowmem" ;;
    *) usage ;;
esac
LIB_PATH=":Mac OS Folder:System Libraries:OpenTransportLib"
LIB_DIR=":Mac OS Folder:System Libraries:"
WANT_SIZE=630782
WANT_SHA=0906cc1a74af9578decfd8dd91811e3ab62a57a4c85435dc7f392034b72f192a
# NOTE 2026-12-25: later project images (net25 and on) carry the project's own F-78 repair at file offset 81148 (99070019 -> b1070018, OTNativeClientLib code+0x276c) besides the name edit, so their fork sha differs from WANT_SHA; this script still starts from the pristine fork.
OFFSET=18488

die() { echo "make_otmod_image: $*" >&2; exit 1; }
for t in hmount hcopy humount hls sha256sum dd cmp cp mv wc tr; do
    command -v "$t" >/dev/null 2>&1 || die "needed tool not found: $t"
done
[ -f "$src" ] || die "source image not found: $src"
src_size=$(wc -c < "$src" | tr -d ' ')
[ "$src_size" = "$want_img_size" ] || die "source image is $src_size bytes, expected $want_img_size for $machine"
[ -x "$inject" ] || die "hfsinject not built: $inject (make build/Release/tools/host/hfsinject)"
for f in OTNetConfiguratorLib OTModl_tcp OTModl_dnr OTModl_udp OTModl_rawip NetLoop NetQuit; do
    [ -f "$bins/$f.bin" ] || die "missing $bins/$f.bin (make -f source/copland/net/otmod/otmod.mk)"
done

abspath() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd -P)" "$(basename "$1")"); }
outdir=$(dirname "$out")
[ -d "$outdir" ] || mkdir -p "$outdir"
src=$(abspath "$src"); out=$(abspath "$out")
[ "$src" != "$out" ] || die "refusing src == out (Rule 15)"
case $out in
    */b15_staged/*|*/assets/disk-images/*|*/ghidra/bin/*) die "refusing to write into $out" ;;
esac
case $out in
    */net_work/*) ;;
    *) [ "$force" = 1 ] || die "out is not inside a net_work folder: $out (use --force-out to override)" ;;
esac

tmp=$(mktemp -d "${TMPDIR:-/tmp}/otmod_img_.XXXXXX")
cleanup() { HOME=$tmp humount >/dev/null 2>&1 || true; rm -rf "$tmp"; }
trap cleanup EXIT INT TERM
export HOME="$tmp"

echo "== copy: $src -> $out"
cp "$src" "$out"
src_sha_before=$(sha256sum "$src" | cut -d' ' -f1)
echo "machine: $machine   mode: $mode   image size: $src_size (as expected)"
echo "source sha256 (before): $src_sha_before"

echo "== extract the data fork of $LIB_PATH from the copy"
hmount "$out" 1 >/dev/null
n=$(hls -R ":" 2>/dev/null | grep -c '^OpenTransportLib$' || true)
hcopy -r "$LIB_PATH" "$tmp/otl.orig"
humount >/dev/null
size=$(wc -c < "$tmp/otl.orig" | tr -d ' ')
sha=$(sha256sum "$tmp/otl.orig" | cut -d' ' -f1)
[ "$size" = "$WANT_SIZE" ] || die "OpenTransportLib data fork is $size bytes, expected $WANT_SIZE"
[ "$sha" = "$WANT_SHA" ] || die "OpenTransportLib data fork SHA-256 is $sha, expected $WANT_SHA"
echo "fork: $size bytes, sha256 $sha (as expected)"

echo "== check the name at data-fork offset $OFFSET"
dd if="$tmp/otl.orig" of="$tmp/name.orig" bs=1 skip=$OFFSET count=24 2>/dev/null
printf 'OTATalkConfiguratorLib\000\000' > "$tmp/name.want"
cmp -s "$tmp/name.orig" "$tmp/name.want" || die "bytes at $OFFSET are not \"OTATalkConfiguratorLib\" + two NULs"
echo "bytes at $OFFSET..$((OFFSET + 23)): OTATalkConfiguratorLib + 2 NULs (as expected)"

newsha=$sha
changed=0
if [ "$mode" = control ]; then
    echo "== control mode: OpenTransportLib is NOT patched (stays $sha)"
else
echo "== patch: OTATalkConfiguratorLib -> OTNetConfiguratorLib"
cp "$tmp/otl.orig" "$tmp/otl.new"
printf 'OTNetConfiguratorLib\000\000' | dd of="$tmp/otl.new" bs=1 seek=$OFFSET conv=notrunc 2>/dev/null
[ "$(wc -c < "$tmp/otl.new" | tr -d ' ')" = "$WANT_SIZE" ] || die "patched fork changed size"
changed=$(cmp -l "$tmp/otl.orig" "$tmp/otl.new" | wc -l | tr -d ' ')
echo "fork bytes changed: $changed (offsets, old, new, octal; offsets are 1-based):"
cmp -l "$tmp/otl.orig" "$tmp/otl.new"
newsha=$(sha256sum "$tmp/otl.new" | cut -d' ' -f1)
echo "patched fork sha256: $newsha"

echo "== write the fork back (hfsinject, data fork only)"
"$inject" "$out" OpenTransportLib "$tmp/otl.new" --out "$tmp/img.new"
mv "$tmp/img.new" "$out"
[ "${n:-1}" = 1 ] || echo "note: hls found $n entries named OpenTransportLib; hfsinject takes the first catalog match, read back below"
hmount "$out" 1 >/dev/null
hcopy -r "$LIB_PATH" "$tmp/otl.back"
humount >/dev/null
cmp -s "$tmp/otl.back" "$tmp/otl.new" || die "read-back of OpenTransportLib differs from the patched fork"
echo "read-back of $LIB_PATH equals the patched fork"

fi

echo "== add the four libraries to $LIB_DIR"
hmount "$out" 1 >/dev/null
hcopy -m "$bins/OTNetConfiguratorLib.bin" "$LIB_DIR"
[ -f "$bins/OTNetStackLib.bin" ] && hcopy -m "$bins/OTNetStackLib.bin" "$LIB_DIR"     # round 11: the shared core library (the three modules import it)
hcopy -m "$bins/OTModl_tcp.bin" "$LIB_DIR"
hcopy -m "$bins/OTModl_dnr.bin" "$LIB_DIR"          # round 19: the name-lookup module (belongs with OTModl$tcp)
[ -f "$bins/OTInetClientLib.bin" ] && hcopy -m "$bins/OTInetClientLib.bin" "$LIB_DIR"   # round 19: the library NetNames imports
hcopy -m "$bins/OTModl_udp.bin" "$LIB_DIR"
hcopy -m "$bins/OTModl_rawip.bin" "$LIB_DIR"
hls -l "$LIB_DIR" | grep -i 'OTNetConfiguratorLib\|OTModl\|OTNetStackLib\|OpenTransportLib'
echo "== add NetLoop and NetQuit to the volume root (NOT Extensions)"
hcopy -m "$bins/NetLoop.bin" ":"
hcopy -m "$bins/NetQuit.bin" ":"
[ -f "$bins/NetDlpi.bin" ] && hcopy -m "$bins/NetDlpi.bin" ":"      # round 9: the DLPI info probe (optional)
[ -f "$bins/NetDlpiC.bin" ] && hcopy -m "$bins/NetDlpiC.bin" ":"    # round 12: DLPI step c (optional)
[ -f "$bins/NetEcho.bin" ] && hcopy -m "$bins/NetEcho.bin" ":"    # round 12: TCP/IP echo over the linked driver (optional)
[ -f "$bins/NetUp.bin" ] && hcopy -m "$bins/NetUp.bin" ":"          # round 10: TCP/IP on/off through the control stream (optional)
[ -f "$bins/NetNames.bin" ] && hcopy -m "$bins/NetNames.bin" ":"      # round 19: name lookups through OTInetClientLib (optional)
[ -f "$bins/NetPorts.bin" ] && hcopy -m "$bins/NetPorts.bin" ":"      # round 8: the port census program (optional)
echo "-- listing of the volume root (type/creator, size, name):"
hls -l ":"
echo "-- NetLoop / NetQuit must be absent from Extensions:"
if hls ":Mac OS Folder:Extensions:" | grep -i 'netloop\|netquit\|netports\|netdlpi\|netdlpic\|netecho\|netnames'; then die "NetLoop, NetQuit or NetPorts found in Extensions"; else echo "(not there: good)"; fi
echo "-- names starting with 'n' in the root (type-select 'netloop' must hit only NetLoop):"
hls ":" | grep -i '^n' || true
humount >/dev/null

echo "== summary"
echo "machine      : $machine"
echo "source image : $src"
echo "result image : $out"
echo "OpenTransportLib: $WANT_SHA -> $newsha ($changed bytes)"
echo "result sha256: $(sha256sum "$out" | cut -d' ' -f1)"
echo "image bytes differing from source: $(cmp -l "$src" "$out" | wc -l | tr -d ' ') (includes hfsutils' volume/catalog bookkeeping)"
src_sha_after=$(sha256sum "$src" | cut -d' ' -f1)
echo "source sha256 (after) : $src_sha_after"
[ "$src_sha_before" = "$src_sha_after" ] || die "SOURCE IMAGE CHANGED (before $src_sha_before, after $src_sha_after)"
echo "source image unchanged."
echo "not run, not booted."
