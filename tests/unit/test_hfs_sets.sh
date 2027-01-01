#!/bin/sh
# test_hfs_sets.sh HFSCHECK - tools/scripts/hfs_sets.sh on synthetic volumes (hformat; no Apple data).
# Exit 77 (skipped) without hfsutils or iconv.
set -eu
export LC_ALL=C
for c in hformat hmount hcopy hmkdir hls hvol humount iconv; do
    command -v "$c" >/dev/null 2>&1 || { echo "SKIP: $c not found"; exit 77; }
done
hfscheck=$1
src=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd -P)
t=$(mktemp -d "${TMPDIR:-/tmp}/test_hfs_sets.XXXXXX")
trap 'rm -rf -- "$t"' EXIT
mkdir -p "$t/home" "$t/repo/tools/scripts" "$t/repo/build/s755_reference" "$t/repo/build/busprobe" \
    "$t/repo/assets/disk-images"
export HOME=$t/home
cp "$src/tools/scripts/hfs_sets.sh" "$t/repo/tools/scripts/"
S=$t/repo/tools/scripts/hfs_sets.sh
PPC=$t/repo/build/s755_reference
export S755_PPC_WORK="$PPC"

fail() { echo "FAIL: $*" >&2; exit 1; }
roman() { printf '%s' "$1" | iconv -f UTF-8 -t MACINTOSH; }
u8() { for b in "$@"; do printf "\\$(printf %03o "$b")"; done; }
poke() { dd of="$1" bs=1 seek="$2" conv=notrunc status=none; }
printf 'data fork\n' >"$t/data"

volume() { truncate -s "$2" "$1"; hformat -l "$3" "$1" >/dev/null; } # FILE SIZE NAME
# add PATH - a file on the mounted volume, with its folders (the data is its own path)
add() {
    d=${1%:*}
    parts=${d#:}
    at=:
    while [ -n "$parts" ]; do
        p=${parts%%:*}
        case $parts in *:*) parts=${parts#*:} ;; *) parts= ;; esac
        at=$at$p
        [ -n "$(hls -d "$at" 2>/dev/null)" ] || hmkdir "$at"
        at=$at:
    done
    printf '%s\n' "$1" >"$t/f"
    hcopy -r "$t/f" "$1"
}
has() { hcopy -r "$1" "$t/got" && [ "$(cat "$t/got")" = "$2" ] || fail "$1 is not $2"; }
listing() { hmount "$1" ${3:+"$3"} >/dev/null; hls -a -l -R "$2" | awk '{$5=$6=$7=""; print}'; humount; }
clean() { "$hfscheck" "$1" >"$t/check" || { cat "$t/check"; fail "$1 is not clean"; }; }
refused() {
    kept=$1
    before=$(sha256sum <"$kept")
    shift
    if sh "$S" "$@" >"$t/log" 2>&1; then fail "not refused: $*"; fi
    grep -q 'Rule 15' "$t/log" || fail "no Rule 15 message: $*"
    [ "$before" = "$(sha256sum <"$kept")" ] || fail "written although refused: $*"
}

# synthetic reference disk: DDM, five partition map entries, 704 blocks
ref=$PPC/s755_reference_pristine_7.5.5.img
head -c $((704 * 512)) /dev/zero >"$ref"
printf ER | poke "$ref" 0
for i in 1 2 3 4 5; do
    printf PM | poke "$ref" $((i * 512))
    type=Apple_Driver
    [ $i != 5 ] || type=Apple_HFS
    printf %s $type | poke "$ref" $((i * 512 + 48))
done

# floppy-set
volume "$t/one.raw" 800k "Disk 1"
hmount "$t/one.raw" >/dev/null
add :Installer
add ":Folder:Sub:Deep File"
humount
volume "$t/two.raw" 800k "Disk 2"
hmount "$t/two.raw" >/dev/null
add :Second
humount
sh "$S" floppy-set "$t/set.img" "$t/one.raw" "$t/two.raw" >"$t/log"
grep -q 'partition 6: Disk 2 at 2304, 1600 blocks' "$t/log" || fail "floppy-set layout"
tail -c +$((704 * 512 + 1)) "$t/set.img" | head -c 819200 | cmp - "$t/one.raw" || fail "floppy 1 changed"
tail -c 819200 "$t/set.img" | cmp - "$t/two.raw" || fail "floppy 2 changed"
hmount "$t/set.img" 2 >/dev/null
has :Second :Second
humount
clean "$t/set.img"
refused "$t/one.raw" floppy-set "$t/one.raw" "$t/one.raw"

# update-volume
VOLNAME=Update sh "$S" update-volume "$t/upd.img" "$t/one.raw" "$t/two.raw" >"$t/log"
grep -q '^Disk 1 4 items' "$t/log" || fail "update-volume items"
hmount "$t/upd.img" 1 >/dev/null
hvol | grep -q '"Update"' || fail "volume name"
has ':Disk 1:Folder:Sub:Deep File' ':Folder:Sub:Deep File'
has ':Disk 2:Second' :Second
has :Installer :Installer
[ -z "$(hls -d :Second 2>/dev/null)" ] || fail "floppy 2 file at the root"
humount
clean "$t/upd.img"
refused "$t/two.raw" update-volume "$t/two.raw" "$t/one.raw" "$t/two.raw"

# copy-tree (first HFS partitions; the source stays as it was)
volume "$t/empty.raw" 800k Empty
sh "$S" floppy-set "$t/dst.img" "$t/empty.raw" >/dev/null
before=$(sha256sum <"$t/set.img")
out=$(sh "$S" copy-tree "$t/set.img" :Folder: "$t/dst.img" :)
[ "$out" = "Folder: 1 files, 1 folders" ] || fail "copy-tree says $out"
[ "$before" = "$(sha256sum <"$t/set.img")" ] || fail "copy-tree wrote its source"
[ "$(listing "$t/set.img" :Folder: 1)" = "$(listing "$t/dst.img" :Folder: 1)" ] || fail "trees differ"
clean "$t/dst.img"

# programs: every source the tool names, on a synthetic PowerPC reference
volume "$t/ref.raw" 4M Ref
hmount "$t/ref.raw" >/dev/null
add ':ClarisWorks 4.0 Folder:ClarisWorks'
add ':HyperCard 2.3:HyperCard'
add ':MacDraw Pro Folder:MacDraw Pro'
add ':Test Programs:Disinfectant 3.7.1:Disinfectant'
add ':Test Programs:Lemmings 1.5.2:Lemmings'
add ':Test Programs:ResEdit 2.1.3:ResEdit'
add "$(roman ':Test Programs:TattleTech 2.84ƒ:TattleTech')"
add ':System Folder:Claris:Claris File'
add :TeachText
for n in 'Apple Modem Tool' 'Claris Kermit Tool' 'Screen Posters' 'Serial Tool' 'TTY Tool' \
    'Text Preview' 'Text Tool' 'VT102 Tool' 'XMODEM Tool'; do add ":System Folder:Extensions:$n"; done
for n in 'Arial MT Cn Lt' 'Bodoni MT Ultra Bold' 'Gill Sans Condensed Bold' 'Klang MT' \
    'New Berolina MT' 'Old English Text MT' 'Script MT Bold'; do add ":System Folder:Fonts:$n"; done
for n in 'Claris Fonts' 'FileMaker Prefs' 'Screen Posters Prefs'; do add ":System Folder:Preferences:$n"; done
humount
sh "$S" floppy-set "$PPC/s755_reference_programs_v1.img" "$t/ref.raw" >/dev/null
volume "$t/cop.raw" 4M Copland
hmount "$t/cop.raw" >/dev/null
for n in Extensions Fonts Preferences; do add ":Mac OS Folder:$n:Keep"; done
humount
golden=$t/repo/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
sh "$S" floppy-set "$golden" "$t/cop.raw" >/dev/null
# BusErrProbe.bin: a MacBinary file made by hfsutils
hmount "$t/two.raw" >/dev/null
hcopy -m :Second "$t/repo/build/busprobe/BusErrProbe.bin"
humount
refused "$golden" programs --out "$golden"
ln "$golden" "$t/link.img"
refused "$golden" programs --golden "$t/link.img" --out "$golden"
before=$(sha256sum <"$golden")
out=$(sh "$S" programs --out "$t/programs.img")
case $out in *": 28 files from s755_reference_programs_v1.img + BusErrProbe; "*) ;; *) fail "programs says $out" ;; esac
[ "$before" = "$(sha256sum <"$golden")" ] || fail "programs wrote the golden image"
hmount "$t/programs.img" 1 >/dev/null
has "$(roman ':Test Programs:TattleTech 2.84ƒ:TattleTech')" "$(roman ':Test Programs:TattleTech 2.84ƒ:TattleTech')"
has ':Mac OS Folder:Fonts:Klang MT' ':System Folder:Fonts:Klang MT'
has ':Mac OS Folder:Claris:Claris File' ':System Folder:Claris:Claris File'
has :BusErrProbe:Second :Second
humount
clean "$t/programs.img"

# import: AppleDouble pair, MacBinary, plain files, a Disk Copy 4.2 image and raw HFS disks
P="$t/68K Test Programs"
mkdir -p "$P/MacsBug 6.5.4a1" "$P/TattleTech 2.84ƒ" "$P/After Dark 3.0d" "$P/hc-23-addmo-ii/HyperCard-2.3" \
    "$P/lemmings_1_5_2"
cp "$t/data" "$P/TattleTech 2.84ƒ/Pair"
# header, 2 entries: resource fork (id 2) at 50, 5 bytes; Finder info (id 9) at 55, 16 bytes
{
    u8 0 5 22 7 0 2 0 0
    head -c 16 /dev/zero
    u8 0 2 0 0 0 2 0 0 0 50 0 0 0 5 0 0 0 9 0 0 0 55 0 0 0 16
    printf 'RSRC!APPLtest'
    head -c 8 /dev/zero
} >"$P/TattleTech 2.84ƒ/Pair.rsrc"
cp "$t/data" "$P/MacsBug 6.5.4a1/Read Me.txt"
cp "$t/repo/build/busprobe/BusErrProbe.bin" "$P/Disinfectant371.bin"
cp "$t/data" "$P/After Dark 3.0d/.hidden"
# names with characters MacRoman lacks (and a decomposed accent): '?' for each, the rest of the name kept
nfd=$(printf 'Cafe\314\201 notes') # "Café notes", decomposed
snow=$(printf 'Snow\342\230\203man')
mkdir -p "$P/After Dark 3.0d/$snow folder"
cp "$t/data" "$P/After Dark 3.0d/$snow folder/$snow and more.txt"
cp "$t/data" "$P/After Dark 3.0d/$snow folder/$nfd"
volume "$t/dc.raw" 800k Inside
hmount "$t/dc.raw" >/dev/null
add ":In Image:File"
humount
for n in ResEdit 'SoundMaster 1.8.5'; do
    {
        head -c 64 /dev/zero
        u8 0 12 128 0
        head -c 14 /dev/zero
        u8 1 0
        cat "$t/dc.raw"
    } >"$P/$n.img"
    cp "$P/TattleTech 2.84ƒ/Pair.rsrc" "$P/$n.img.rsrc"
done
cp "$t/dc.raw" "$P/lemmings_1_5_2/Lemmings_1_5_2.dsk"
cp "$t/dc.raw" "$P/Glider Pro.dsk"
volume "$t/sys.raw" 8M System
sh "$S" floppy-set "$PPC/s755_reference.img" "$t/sys.raw" >/dev/null
S755_TEST_PROGRAMS=$P sh "$S" import >"$t/log"
grep -q 'Pair (APPL/test)' "$PPC/import_log.txt" || fail "no AppleDouble line in the log"
grep -q 'volume Glider Pro.dsk -> :Test Programs:Glider PRO: (1 files)' "$PPC/import_log.txt" || fail "no volume line"
hmount "$PPC/s755_reference.img" 1 >/dev/null
pair=$(roman ':Test Programs:TattleTech 2.84ƒ:Pair')
hls -l "$pair" | grep -q 'APPL/test  *5  *10 ' || fail "AppleDouble forks or Finder info"
hls -l ':Test Programs:MacsBug 6.5.4a1:Read Me.txt' | grep -q 'TEXT/ttxt' || fail "text type"
listed=$(hls ':Test Programs:After Dark 3.0d (installer):Snow?man folder:')
for n in 'Snow?man and more.txt' 'Cafe? notes'; do
    printf '%s\n' "$listed" | grep -qxF "$n" || fail "no '$n' in the folder, only: $listed"
done
has ':Test Programs:Disinfectant 3.7.1:Second' :Second
has ':Test Programs:After Dark 3.0d (installer):.hidden' 'data fork'
has ':Test Programs:ResEdit:In Image:File' ':In Image:File'
has ':Test Programs:Lemmings 1.5.2:In Image:File' ':In Image:File'
humount
clean "$PPC/s755_reference.img"
# a missing program folder: the import stops, no empty folder stands in for it
mv "$P/After Dark 3.0d" "$t/away"
if S755_TEST_PROGRAMS=$P sh "$S" import >"$t/log" 2>&1; then fail "import without a source folder"; fi
grep -q 'missing: .*After Dark 3.0d' "$t/log" || fail "no message for the missing folder"
mv "$t/away" "$P/After Dark 3.0d"
echo "hfs_sets: all checks passed"
