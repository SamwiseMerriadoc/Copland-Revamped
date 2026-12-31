#!/bin/sh
# make_nettest_image.sh - make the scratch pm7500 disk for the Open Transport "do-nothing test".
#
# What it does (POSIX sh + hfsutils + dd/cmp/sha256sum + the project's hfsinject; no Python):
#   1. copies the SOURCE image (default: the pm7500 golden assets/disk-images/copland_b3_piedmont_256mb_pm7500.img) to OUT (default
#      build/net_work/nettest/pm7500_nettest.img). The source is only read (Rule 15); the script refuses
#      OUT == SOURCE and any OUT that is not a new path inside a "net_work" folder unless --force-out.
#   2. extracts the data fork of "Mac OS Folder:System Libraries:OpenTransportLib" from the copy and checks
#      its size (630,782 B) and SHA-256 (0906cc1a...f192a);
#   3. checks that bytes 18488..18511 are "OTATalkConfiguratorLib" + two NULs (the name OTConfigScan loads);
#   4. changes them to "OTNetConfiguratorLib" + two NULs (22 bytes; 20 characters; nothing else changes);
#   5. writes the patched fork back with hfsinject (data fork only; the 'cfrg' resource fork is checked
#      untouched by hfsinject itself) and reads it back to compare;
#   6. adds OTNetConfiguratorLib and OTModl$nettest (MacBinary 'shlb' files from nettest.mk) to
#      "Mac OS Folder:System Libraries" with hcopy -m;
#   7. prints a summary: differing bytes of the fork, the folder listing, the SHA-256 of the result.
# It never starts an emulator and never runs the result. hfsutils rewrites the volume's modification date
# on the COPY (see the memory note "hmount changes images"); the source is not touched.
#
# Modes (--mode):
#   patched  (default) the disk described above: OpenTransportLib patched + the two files.
#   control  negative control A (RUNLIST step 7): the two files are added but OpenTransportLib is NOT patched
#            (steps 4-5 are skipped; default out pm7500_nettest_control.img).
#   probe    OBSOLETE (refuses to run): it put NetProbe as an 'appe' in Extensions; SystemProcess did not start it,
#            and NetProbe is now an ordinary APPL that the Finder starts: use probe-byname.
#   probe-byname  as "patched", plus NetProbe at the ROOT of the boot volume (":NetProbe", NOT in Extensions, so it
#            cannot start at boot) for the harness's `--open-by-name netprobe` (Finder type-select + Cmd+O), and a plain
#            fragment copy of the module named exactly "nettest" in System Libraries next to OTModl$nettest (it logs
#            "NETTEST: (plain-name copy) ..."; reviewer K-09: which naming rule does the kernel use?)
#            (default out pm7500_nettest_probe_byname.img).
# The source image's SHA-256 is printed before and after.
#
# usage: make_nettest_image.sh [--mode patched|control|probe|probe-byname] [--src IMG] [--out IMG] [--bins DIR]
#                              [--hfsinject PATH] [--force-out]
set -eu

here=$(cd "$(dirname "$0")" && pwd -P)
root=$(cd "$here/../../.." && pwd -P)               # the repository / worktree root
bw=$(cd "$root/.." && pwd -P)                         # .../copland-os/build
src="$bw/../assets/disk-images/copland_b3_piedmont_256mb_pm7500.img"   # the pm7500 golden (since 2026-12-23); --src overrides
out="$bw/net_work/nettest/pm7500_nettest.img"
bins="$root/build/nettest"
inject="$root/build/Release/tools/host/hfsinject"
force=0
mode=patched
out_given=0
usage() { echo "usage: $0 [--mode patched|control|probe|probe-byname] [--src IMG] [--out IMG] [--bins DIR] [--hfsinject PATH] [--force-out]" >&2; exit 2; }
while [ $# -gt 0 ]; do
    case $1 in
        --src) [ $# -ge 2 ] || usage; src=$2; shift 2 ;;
        --out) [ $# -ge 2 ] || usage; out=$2; out_given=1; shift 2 ;;
        --mode) [ $# -ge 2 ] || usage; mode=$2; shift 2 ;;
        --bins) [ $# -ge 2 ] || usage; bins=$2; shift 2 ;;
        --hfsinject) [ $# -ge 2 ] || usage; inject=$2; shift 2 ;;
        --force-out) force=1; shift ;;
        *) usage ;;
    esac
done

case $mode in
    patched) ;;
    control) [ "$out_given" = 1 ] || out="$bw/net_work/nettest/pm7500_nettest_control.img" ;;
    probe)   echo "make_nettest_image: mode probe is obsolete (NetProbe is an APPL started by the Finder): use --mode probe-byname" >&2; exit 2 ;;
    probe-byname) [ "$out_given" = 1 ] || out="$bw/net_work/nettest/pm7500_nettest_probe_byname.img" ;;
    *) usage ;;
esac
LIB_PATH=":Mac OS Folder:System Libraries:OpenTransportLib"
LIB_DIR=":Mac OS Folder:System Libraries:"
WANT_SIZE=630782
WANT_SHA=0906cc1a74af9578decfd8dd91811e3ab62a57a4c85435dc7f392034b72f192a
OFFSET=18488

die() { echo "make_nettest_image: $*" >&2; exit 1; }
for t in hmount hcopy humount hls sha256sum dd cmp cp mv wc tr; do
    command -v "$t" >/dev/null 2>&1 || die "needed tool not found: $t"
done
[ -f "$src" ] || die "source image not found: $src"
[ -x "$inject" ] || die "hfsinject not built: $inject (make build/Release/tools/host/hfsinject)"
[ -f "$bins/OTNetConfiguratorLib.bin" ] || die "missing $bins/OTNetConfiguratorLib.bin (make -f source/copland/nettest/nettest.mk)"
[ -f "$bins/OTModl_nettest.bin" ] || die "missing $bins/OTModl_nettest.bin"
if [ "$mode" = probe-byname ]; then
    [ -f "$bins/nettest_plain.bin" ] || die "missing $bins/nettest_plain.bin (make -f source/copland/nettest/nettest.mk)"
fi
if [ "$mode" = probe ] || [ "$mode" = probe-byname ]; then
    [ -f "$bins/NetProbe.bin" ] || die "missing $bins/NetProbe.bin (make -f source/copland/nettest/nettest.mk)"
fi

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

tmp=$(mktemp -d "${TMPDIR:-/tmp}/nettest_img_.XXXXXX")
cleanup() { HOME=$tmp humount >/dev/null 2>&1 || true; rm -rf "$tmp"; }
trap cleanup EXIT INT TERM
export HOME="$tmp"

echo "== copy: $src -> $out"
cp "$src" "$out"
src_sha_before=$(sha256sum "$src" | cut -d' ' -f1)
echo "mode: $mode"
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

echo "== add the two libraries to $LIB_DIR"
hmount "$out" 1 >/dev/null
hcopy -m "$bins/OTNetConfiguratorLib.bin" "$LIB_DIR"
hcopy -m "$bins/OTModl_nettest.bin" "$LIB_DIR"
hls -l "$LIB_DIR" | grep -i 'OTNetConfiguratorLib\|OTModl\|OpenTransportLib'
if [ "$mode" = probe ]; then
    echo "== probe mode: add NetProbe to :Mac OS Folder:Extensions:"
    hcopy -m "$bins/NetProbe.bin" ":Mac OS Folder:Extensions:"
    hls -l ":Mac OS Folder:Extensions:" | grep -i 'NetProbe'
fi
if [ "$mode" = probe-byname ]; then
    echo "== probe-byname mode: add the plain-name module copy 'nettest' to $LIB_DIR"
    hcopy -m "$bins/nettest_plain.bin" "$LIB_DIR"
    hls -l "$LIB_DIR" | grep -i 'nettest\|OTNetConfiguratorLib\|OTModl'
    echo "== probe-byname mode: add NetProbe to the volume root (NOT Extensions)"
    hcopy -m "$bins/NetProbe.bin" ":"
    echo "-- listing of the volume root (type/creator, size, name):"
    hls -l ":"
    echo "-- NetProbe must be absent from Extensions:"
    if hls ":Mac OS Folder:Extensions:" | grep -i 'netprobe'; then die "NetProbe found in Extensions"; else echo "(not there: good)"; fi
    echo "-- names starting with 'n' in the root (type-select 'netprobe' must hit only NetProbe):"
    hls ":" | grep -i '^n' || true
fi
humount >/dev/null

echo "== summary"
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
