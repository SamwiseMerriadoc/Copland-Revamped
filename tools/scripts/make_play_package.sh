#!/bin/sh
# make_play_package.sh - build the "Copland Play" folder: one program (copland_play_launcher.sh) with
# everything it needs to start the newest local Copland in the emulator.
#
# The package holds Apple's files (system software and ROMs): it stays on this machine and is never
# shared or committed. Inside the repository this script writes only under build/play_package_work/.

set -u

PROG=make_play_package.sh
MARKER='copland-play-package 1'
MACHINES='pm7500 pmg3dt pm7100'

die() { printf '%s: %s\n' "$PROG" "$*" >&2; exit 1; }

usage() {
    cat <<EOF
usage: $PROG --out <package folder> --enduser <folder> [--alias <path>] [--label <text>] [--force]
         [--testers --ppc-image <image> --ia-image <image> [--enduser-skip-ppc <names>]] [--uncommitted-play]

  --out      the package folder to make
  --enduser  folder with pm7500/, pmg3dt/ and pm7100/, each holding one end-user disk
             (Copland_*_EndUser_*.img) and its build text. Required: no build is guessed.
             Example, from the repository folder: build/keyless_start/pp04b_b11
  --alias    make (or replace) a link at this path that starts the package
  --label    build label shown by the program (default: from the repository's history)
  --force    replace an existing package folder
  --testers  put the three tester program sets on all six disks in the package (the source images
             are never written). Needs both of:
  --ppc-image <image>  disk image holding the folder "PPC Testers"
             Today's, from the repository folder: build/ppc_testers_20261218/ppc_pm7500.img
  --ia-image <image>   disk image holding the folder "IA Testers"
             Today's, from the repository folder: build/b4b11_all_staged/ia_staged_pm7500.img
             The 68K (System 7.5.5) set is fixed by tests/b3_native_reference/compare/
             make_copland_programs_image.py: $P68K_REL and
             $BUSPROBE_REL, both in the repository folder.
  --enduser-skip-ppc <name>:<name>:...  folders of "PPC Testers" left off the END-USER disks (the
             developer disks get all of them). Today's, the seven that do not load on Copland yet:
             "IE 5.1.7:Outlook Express 5:WhatRoute:WorldText:Sherlock 2:StuffIt Expander 6:DropStuff 6"
  --uncommitted-play  build copland_play with the uncommitted changes in tools/host/copland_play and
             tools/host/libcoplandhost (no other uncommitted file is used)

The developer images are taken from assets/disk-images/. copland_play is built from the last
commit (HEAD), not from uncommitted work, unless --uncommitted-play is given.
With --testers a disk must end with this much free space (test knobs):
  COPLAND_PACKAGE_MIN_FREE_MB          developer disks, default 8
  COPLAND_PACKAGE_MIN_FREE_ENDUSER_MB  end-user disks, default 100: Copland writes about 70 MB of
                                       memory files there at the first start
EOF
}

# the sources make_copland_programs_image.py reads (fixed in that script), from the repository folder
P68K_REL=build/s755_reference/s755_reference_programs_v1.img
BUSPROBE_REL=build/busprobe/BusErrProbe.bin
PLAY_DIRS='tools/host/copland_play tools/host/libcoplandhost'

OUT=
ENDUSER=
ALIAS=
LABEL=
FORCE=0
TESTERS=0
PPC_IMAGE=
IA_IMAGE=
UNCOMMITTED=0
SKIP_PPC=
while [ $# -gt 0 ]; do
    case $1 in
    --enduser-skip-ppc)
        [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"
        SKIP_PPC=$2
        shift
        ;;
    --ppc-image | --ia-image)
        [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"
        case $1 in
        --ppc-image) PPC_IMAGE=$2 ;;
        --ia-image) IA_IMAGE=$2 ;;
        esac
        shift
        ;;
    --testers) TESTERS=1 ;;
    --uncommitted-play) UNCOMMITTED=1 ;;
    --out | --enduser | --alias | --label)
        [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"
        case $1 in
        --out) OUT=$2 ;;
        --enduser) ENDUSER=$2 ;;
        --alias) ALIAS=$2 ;;
        --label) LABEL=$2 ;;
        esac
        shift
        ;;
    --force) FORCE=1 ;;
    -h | --help) usage; exit 0 ;;
    *) usage >&2; die "unknown option '$1'" ;;
    esac
    shift
done
[ -n "$OUT" ] || { usage >&2; die "--out is required"; }
[ -n "$ENDUSER" ] || { usage >&2; die "--enduser is required"; }
case $LABEL in *'
'*) die "--label must be one line" ;; esac
MIN_FREE_MB=${COPLAND_PACKAGE_MIN_FREE_MB:-8}
case $MIN_FREE_MB in '' | *[!0-9]*) die "COPLAND_PACKAGE_MIN_FREE_MB needs a whole number" ;; esac
MIN_FREE_ENDUSER_MB=${COPLAND_PACKAGE_MIN_FREE_ENDUSER_MB:-100}
case $MIN_FREE_ENDUSER_MB in
'' | *[!0-9]*) die "COPLAND_PACKAGE_MIN_FREE_ENDUSER_MB needs a whole number" ;;
esac
case $SKIP_PPC in *'
'*) die "--enduser-skip-ppc must be one line" ;; esac
[ "$TESTERS" = 1 ] || [ -z "$SKIP_PPC" ] || die "--enduser-skip-ppc is only used with --testers"
if [ "$TESTERS" = 1 ]; then
    [ -n "$PPC_IMAGE" ] || die "--testers needs --ppc-image (no build is guessed; see --help)"
    [ -n "$IA_IMAGE" ] || die "--testers needs --ia-image (no build is guessed; see --help)"
else
    [ -z "$PPC_IMAGE$IA_IMAGE" ] || die "--ppc-image and --ia-image are only used with --testers"
fi

for c in git cmake tar sha256sum od readlink flock date; do
    command -v "$c" >/dev/null 2>&1 || die "$c not found"
done
if [ "$TESTERS" = 1 ]; then
    for c in python3 hmount hls hcopy hmkdir hvol humount cmp grep sed stat iconv; do
        command -v "$c" >/dev/null 2>&1 || die "$c not found (needed for --testers)"
    done
fi

# ------------------------------------------------------------------ places

SELF=$(readlink -f -- "$0") || die "cannot find my own location"
SCRIPTS=$(dirname -- "$SELF")
REPO=$(readlink -f -- "$SCRIPTS/../..")
WS=$(dirname -- "$REPO")
WORK=$REPO/build/play_package_work
[ -d "$REPO/tools/host/copland_play" ] || die "$REPO is not the repository"

[ ! -L "$OUT" ] || die "--out is a link; give the folder itself: $OUT"
OUT=$(readlink -m -- "$OUT") || die "bad --out"
case $OUT in
/) die "--out must not be /" ;;
"$WORK"/src | "$WORK"/src/* | "$WORK"/cmake | "$WORK"/cmake/* | "$WORK"/scratch.*)
    die "--out must not be in the build or scratch folders" ;;
"$WORK"/*) ;;
"$REPO" | "$REPO"/*) die "--out must be outside the repository (or under build/play_package_work/)" ;;
esac
[ -z "${HOME:-}" ] || [ "$OUT" != "$(readlink -m -- "$HOME")" ] || die "--out must not be the home folder"
data=${XDG_DATA_HOME:-${HOME:-/nonexistent}/.local/share}
case $OUT/ in
"$(readlink -m -- "$data")"/copland-play/* | "$(readlink -m -- "$data")"/copland-play-package/*)
    die "--out must not be in a play state folder" ;;
esac
if [ -e "$OUT" ]; then
    [ "$FORCE" = 1 ] || die "$OUT exists already; use --force to replace it"
    if [ ! -d "$OUT" ] || [ ! -f "$OUT/VERSION.txt" ] || [ "$(head -n 1 "$OUT/VERSION.txt")" != "$MARKER" ]; then
        die "$OUT is not a package made by this script; not touching it"
    fi
fi

if [ -n "$ALIAS" ]; then
    case $ALIAS in /*) ;; *) ALIAS=$PWD/$ALIAS ;; esac
    ALIAS_DIR=$(readlink -f -- "$(dirname -- "$ALIAS")") || die "the folder for --alias does not exist: $ALIAS"
    [ -d "$ALIAS_DIR" ] || die "the folder for --alias does not exist: $ALIAS"
    ALIAS=$ALIAS_DIR/$(basename -- "$ALIAS")
    case $ALIAS in
    "$OUT" | "$OUT"/*) die "--alias must be outside the package folder" ;;
    "$WORK"/*) ;;
    "$REPO"/*) die "--alias must be outside the repository" ;;
    esac
    if [ -e "$ALIAS" ] || [ -L "$ALIAS" ]; then
        [ -L "$ALIAS" ] || die "$ALIAS exists and is not a link; not replacing it"
    fi
fi

# ------------------------------------------------------------------ inputs

[ -d "$ENDUSER" ] || die "no such end-user folder: $ENDUSER"
ENDUSER=$(readlink -f -- "$ENDUSER")

need() { [ -f "$1" ] && [ -r "$1" ] || die "missing or unreadable: $1"; }

# the one file matching FOLDER/PATTERN
one() {
    found=
    for f in "$1"/$2; do
        [ -f "$f" ] || continue
        [ -z "$found" ] || die "more than one $2 in $1"
        found=$f
    done
    [ -n "$found" ] || die "no $2 in $1"
    printf '%s\n' "$found"
}

# names copland_play expects (its machine table)
golden_name() {
    case $1 in
    pm7500) echo copland_b3_piedmont_256mb_pm7500.img ;;
    pmg3dt) echo copland_b3_piedmont_256mb_gossamer.img ;;
    pm7100) echo copland_b3_piedmont_256mb_pm7100.img ;;
    esac
}
rom_name() {
    case $1 in
    pm7500) echo '1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM' ;;
    pmg3dt) echo '1997-11 - 79D68D63 - Power Mac G3 desktop.ROM' ;;
    pm7100) echo '1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM' ;;
    esac
}
find_rom() {
    name=$(rom_name "$1")
    for f in "$REPO/assets/rom/$name" "$WS/Old_World_Mac_Roms/4MB ROMs/$name"; do
        if [ -f "$f" ]; then printf '%s\n' "$f"; return 0; fi
    done
    die "ROM not found for $1: $name"
}

# hex FILE OFFSET COUNT - COUNT bytes as hex digits
hex() { od -An -v -tx1 -j "$2" -N "$3" "$1" | tr -d ' \n'; }

# The same test as disk_starts_itself() in copland_play.c. The Apple partition map has one entry per
# 512-byte block from block 1; each begins "PM" (hex 504d), holds the start block (big-endian) at
# byte 8 and the type name at byte 48. A disk that starts by itself has an Apple_Driver43 partition
# (hex 4170706c655f4472697665723433, then a zero byte) with "CLdr" (hex 434c6472) at its byte 4.
starts_itself() {
    i=1
    while [ "$i" -lt 64 ]; do
        at=$((i * 512))
        [ "$(hex "$1" "$at" 2)" = 504d ] || return 1
        if [ "$(hex "$1" $((at + 48)) 15)" = 4170706c655f447269766572343300 ]; then
            start=$((0x$(hex "$1" $((at + 8)) 4)))
            if [ "$start" -lt $((0x400000)) ] && [ "$(hex "$1" $((start * 512 + 4)) 4)" = 434c6472 ]; then
                return 0
            fi
        fi
        i=$((i + 1))
    done
    return 1
}

# ------------------------------------------------------------------ tester programs

T68K=$REPO/tests/b3_native_reference/compare/make_copland_programs_image.py
TTREE=$REPO/tools/s755-reference/ppc/copy_hfs_tree.py

# mac COMMAND... - an hfsutils command with its state ($HOME/.hcwd) in a private folder, so that
# other sessions on this machine are never disturbed. LC_ALL=C: Mac names are not UTF-8.
mac() { HOME=$MAC_HOME LC_ALL=C "$@"; }

# mount_hfs IMAGE - the first HFS partition
mount_hfs() { mac hmount "$1" 1 >/dev/null 2>&1; }
unmount_hfs() { mac humount >/dev/null 2>&1; }

# exists PATH - on the mounted volume. hls ends with status 0 also for a missing name (it only
# complains on stderr), so look at what it prints.
exists() { [ -n "$(mac hls -d "$1" 2>/dev/null)" ]; }

# count_files FOLDER - the files (not folders) under a folder of the mounted volume
count_files() {
    [ "$1" = : ] || exists "$1" || return 1
    listing=$(mac hls -a -1 -F -R "$1" 2>/dev/null) || return 1
    printf '%s\n' "$listing" | LC_ALL=C grep -c -v -e ':$' -e '^$'
    return 0
}

# hfs_range IMAGE - "start count" (sectors) of the first Apple_HFS partition; nothing for a bare volume
hfs_range() {
    i=1
    while [ "$i" -lt 64 ]; do
        at=$((i * 512))
        [ "$(hex "$1" "$at" 2)" = 504d ] || break
        if [ "$(hex "$1" $((at + 48)) 10)" = 4170706c655f48465300 ]; then
            printf '%s %s\n' $((0x$(hex "$1" $((at + 8)) 4))) $((0x$(hex "$1" $((at + 12)) 4)))
            return 0
        fi
        i=$((i + 1))
    done
    return 0
}

# outside_unchanged BEFORE AFTER - same size, and the same bytes before and after the HFS partition
outside_unchanged() {
    [ "$(stat -L -c %s -- "$1")" = "$(stat -L -c %s -- "$2")" ] || return 1
    range=$(hfs_range "$1")
    [ "$range" = "$(hfs_range "$2")" ] || return 1
    [ -n "$range" ] || return 0 # a bare volume has nothing outside it
    head_bytes=$((${range% *} * 512))
    tail_at=$((head_bytes + ${range#* } * 512))
    cmp -s -n "$head_bytes" -- "$1" "$2" || return 1
    cmp -s -i "$tail_at" -- "$1" "$2"
}

# to_mac TEXT - a name as hfsutils wants it (MacRoman); the Python tools and the options use UTF-8
to_mac() { printf '%s' "$1" | iconv -f UTF-8 -t MACINTOSH; }

# skipped NAME - NAME is one of the --enduser-skip-ppc folders
skipped() {
    case ":$SKIP_PPC:" in *":$1:"*) return 0 ;; esac
    return 1
}

# Read the folders of "PPC Testers" on the mounted source into $SCRATCH/ppc.folders, one line
# "files|name" each, check the --enduser-skip-ppc names against them and set SKIP_PPC (tidied),
# PPC_FOLDERS and PPC_KEPT_FILES (the files the end-user disks get).
read_ppc_folders() {
    listing=$(mac hls -a -1 -F ':PPC Testers:' 2>/dev/null | iconv -f MACINTOSH -t UTF-8) ||
        die "cannot list \"PPC Testers\" in --ppc-image"
    printf '%s\n' "$listing" | sed -n 's/:$//p' >"$SCRATCH/ppc.names"
    set -f
    old_ifs=$IFS
    IFS=:
    # shellcheck disable=SC2086 # split at ':' only; no Mac name holds one
    set -- $SKIP_PPC
    IFS=$old_ifs
    set +f
    SKIP_PPC=
    for ppc_name in "$@"; do
        [ -n "$ppc_name" ] || continue
        LC_ALL=C grep -q -x -F -e "$ppc_name" "$SCRATCH/ppc.names" ||
            die "--enduser-skip-ppc: there is no folder \"$ppc_name\" in \"PPC Testers\" of $PPC_IMAGE (it has: $(tr '\n' ':' <"$SCRATCH/ppc.names"))"
        SKIP_PPC=${SKIP_PPC:+$SKIP_PPC:}$ppc_name
    done
    PPC_FOLDERS=0
    PPC_KEPT_FILES=0
    in_folders=0
    : >"$SCRATCH/ppc.folders"
    while IFS= read -r ppc_name; do
        n=$(count_files ":PPC Testers:$(to_mac "$ppc_name"):") || die "cannot list \"$ppc_name\" in --ppc-image"
        printf '%s|%s\n' "$n" "$ppc_name" >>"$SCRATCH/ppc.folders"
        PPC_FOLDERS=$((PPC_FOLDERS + 1))
        in_folders=$((in_folders + n))
        skipped "$ppc_name" || PPC_KEPT_FILES=$((PPC_KEPT_FILES + n))
    done <"$SCRATCH/ppc.names"
    # folders are copied one by one for the end-user disks, so a loose file would be lost
    [ -z "$SKIP_PPC" ] || [ "$in_folders" = "$PPC_FILES" ] ||
        die "--enduser-skip-ppc: \"PPC Testers\" holds files outside its folders; this is not supported"
}

# private COPY of an image that may be written
private_copy() { { cp -L --reflink=auto -- "$1" "$2" && chmod u+w -- "$2"; } || die "cannot copy $1"; }

# snapshot the three sources once (all six disks get the same bytes) and read what they hold
prepare_testers() {
    MAC_HOME=$SCRATCH/home
    mkdir -p -- "$MAC_HOME" "$SCRATCH/src" || die "cannot create $SCRATCH"
    private_copy "$PPC_IMAGE" "$SCRATCH/src/ppc.img"
    private_copy "$IA_IMAGE" "$SCRATCH/src/ia.img"
    private_copy "$REPO/$P68K_REL" "$SCRATCH/src/68k.img"
    PPC_SHA=$(sum "$SCRATCH/src/ppc.img") || exit 1
    IA_SHA=$(sum "$SCRATCH/src/ia.img") || exit 1
    P68K_SHA=$(sum "$SCRATCH/src/68k.img") || exit 1
    BUSPROBE_SHA=$(sum "$REPO/$BUSPROBE_REL") || exit 1

    mount_hfs "$SCRATCH/src/ppc.img" || die "--ppc-image is not an HFS disk image: $PPC_IMAGE"
    PPC_FILES=$(count_files ':PPC Testers:') || die "no \"PPC Testers\" folder in --ppc-image: $PPC_IMAGE"
    read_ppc_folders
    unmount_hfs
    mount_hfs "$SCRATCH/src/ia.img" || die "--ia-image is not an HFS disk image: $IA_IMAGE"
    IA_FILES=$(count_files ':IA Testers:') || die "no \"IA Testers\" folder in --ia-image: $IA_IMAGE"
    unmount_hfs
    { [ "$PPC_FILES" -gt 0 ] && [ "$IA_FILES" -gt 0 ]; } || die "a tester folder holds no files"
}

# add_testers IMAGE NAME MACHINE EDITION - put the three sets on IMAGE (a copy inside the new
# package); an end-user disk leaves out the --enduser-skip-ppc folders. Sets FREE_MB. Every tool
# works on private copies; IMAGE is replaced only after all checks passed.
add_testers() {
    target=$1
    what=$2
    skip=
    [ "$4" != enduser ] || skip=$SKIP_PPC
    d=$SCRATCH/$what
    MAC_HOME=$d/home
    mkdir -p -- "$d/home" "$d/tmp" || die "cannot create $d"
    case $3 in pmg3dt) kind=pmg3dt ;; *) kind=pm7500 ;; esac # the script has no 7100 choice; same files
    private_copy "$target" "$d/before.img"
    private_copy "$target" "$d/golden.img"
    mount_hfs "$d/golden.img" || die "$what: cannot read the disk"
    files_before=$(count_files :) || die "$what: cannot list the disk"
    unmount_hfs

    printf '%s: %s: 68K set\n' "$PROG" "$what"
    HOME=$d/home TMPDIR=$d/tmp python3 -B "$T68K" --machine "$kind" --golden "$d/golden.img" \
        --out "$d/work.img" >"$d/68k.log" 2>&1 || { tail -n 15 "$d/68k.log" >&2; die "$what: the 68K set failed"; }
    n68k=$(sed -n 's/^.*: \([0-9][0-9]*\) files from .*/\1/p' "$d/68k.log")
    [ -n "$n68k" ] || die "$what: the 68K script did not say how many files it copied"

    printf '%s: %s: PPC Testers\n' "$PROG" "$what"
    private_copy "$SCRATCH/src/ppc.img" "$d/ppc.img"
    if [ -z "$skip" ]; then
        ppc_files=$PPC_FILES
        HOME=$d/home TMPDIR=$d/tmp python3 -B "$TTREE" "$d/ppc.img" ':PPC Testers:' "$d/work.img" : \
            >"$d/ppc.log" 2>&1 || { tail -n 15 "$d/ppc.log" >&2; die "$what: copying PPC Testers failed"; }
    else
        # the tool copies one whole folder: make "PPC Testers" here, then copy each kept folder into it
        ppc_files=$PPC_KEPT_FILES
        mount_hfs "$d/work.img" || die "$what: cannot open the disk"
        mac hmkdir ':PPC Testers' || die "$what: cannot make the folder PPC Testers"
        unmount_hfs
        while IFS='|' read -r n ppc_name; do
            ! skipped "$ppc_name" || continue
            HOME=$d/home TMPDIR=$d/tmp python3 -B "$TTREE" "$d/ppc.img" ":PPC Testers:$ppc_name:" "$d/work.img" \
                ':PPC Testers:' </dev/null >"$d/ppc.log" 2>&1 ||
                { tail -n 15 "$d/ppc.log" >&2; die "$what: copying \"$ppc_name\" failed"; }
        done <"$SCRATCH/ppc.folders"
    fi
    printf '%s: %s: IA Testers\n' "$PROG" "$what"
    private_copy "$SCRATCH/src/ia.img" "$d/ia.img"
    HOME=$d/home TMPDIR=$d/tmp python3 -B "$TTREE" "$d/ia.img" ':IA Testers:' "$d/work.img" : \
        >"$d/ia.log" 2>&1 || { tail -n 15 "$d/ia.log" >&2; die "$what: copying IA Testers failed"; }

    printf '%s: %s: catalog clean-up and disk check\n' "$PROG" "$what"
    "$GOLDENPATCH_BIN" --clear-start-blocks --src "$d/work.img" --out "$d/done.img" >"$d/clean.log" 2>&1 ||
        { tail -n 15 "$d/clean.log" >&2; die "$what: goldenpatch --clear-start-blocks failed"; }
    "$HFSCHECK_BIN" "$d/done.img" >"$d/check.log" 2>&1 ||
        { tail -n 15 "$d/check.log" >&2; die "$what: the disk check is not clean"; }
    tail -n 1 "$d/check.log" | sed "s|^.*/done.img:|$PROG: $what: disk check:|"
    outside_unchanged "$d/before.img" "$d/done.img" ||
        die "$what: bytes outside the HFS partition changed; stopping"

    # read back from a further copy, so the finished image is not touched again
    private_copy "$d/done.img" "$d/view.img"
    mount_hfs "$d/view.img" || die "$what: cannot read the finished disk"
    bytes=$(mac hvol 2>/dev/null | sed -n 's/^Volume has \([0-9][0-9]*\) bytes free.*/\1/p')
    [ -n "$bytes" ] || die "$what: cannot read the free space"
    FREE_MB=$((bytes / 1048576))
    for item in 'PPC Testers' 'IA Testers' 'Test Programs' 'ClarisWorks 4.0 Folder' 'HyperCard 2.3' \
        'MacDraw Pro Folder' TeachText BusErrProbe; do
        exists ":$item" || die "$what: \"$item\" is missing on the finished disk"
    done
    got=$(count_files ':PPC Testers:')
    [ "$got" = "$ppc_files" ] || die "$what: PPC Testers has $got files, expected $ppc_files"
    ppc_kept=0
    while IFS='|' read -r n ppc_name; do
        folder=":PPC Testers:$(to_mac "$ppc_name"):"
        if [ -n "$skip" ] && skipped "$ppc_name"; then
            ! exists "$folder" || die "$what: \"$ppc_name\" is on the disk although it was to be left out"
        else
            got=$(count_files "$folder") || die "$what: \"$ppc_name\" is missing from PPC Testers"
            [ "$got" = "$n" ] || die "$what: \"$ppc_name\" has $got files, the source $n"
            ppc_kept=$((ppc_kept + 1))
        fi
    done <"$SCRATCH/ppc.folders"
    got=$(count_files ':IA Testers:')
    [ "$got" = "$IA_FILES" ] || die "$what: IA Testers has $got files, the source $IA_FILES"
    files_after=$(count_files :) || die "$what: cannot list the finished disk"
    expected=$((files_before + n68k + 1 + ppc_files + IA_FILES)) # 1: BusErrProbe
    [ "$files_after" = "$expected" ] ||
        die "$what: $files_after files on the disk, expected $expected (a file was replaced or lost)"
    # the 68K folders, each against the same folder of the source disk
    {
        printf '%s\n' ':ClarisWorks 4.0 Folder:' ':HyperCard 2.3:' ':MacDraw Pro Folder:'
        mac hls -a -1 -F ':Test Programs:' | LC_ALL=C sed -n 's/^\(.*\):$/:Test Programs:\1:/p'
    } >"$d/folders"
    counts=
    while IFS= read -r folder; do
        got=$(count_files "$folder") || die "$what: cannot list $folder"
        counts="$counts$got|$folder
"
    done <"$d/folders"
    claris=$(count_files ':Mac OS Folder:Claris:') || die "$what: no Claris folder in Mac OS Folder"
    unmount_hfs
    mount_hfs "$SCRATCH/src/68k.img" || die "cannot read the 68K source"
    total=0
    while IFS='|' read -r got folder; do
        [ -n "$folder" ] || continue
        want=$(count_files "$folder") || die "cannot list $folder on the 68K source"
        [ "$got" = "$want" ] || die "$what: $folder has $got files, the source $want"
        total=$((total + 1))
    done <<EOF
$counts
EOF
    want=$(count_files ':System Folder:Claris:') || die "no Claris folder on the 68K source"
    [ "$claris" = "$want" ] || die "$what: Claris has $claris files, the source $want"
    unmount_hfs
    printf '%s: %s: checked: 68K %s files (%s folders + Claris match) + BusErrProbe, PPC %s (%s of %s folders), IA %s; %s MB free\n' \
        "$PROG" "$what" "$n68k" "$total" "$ppc_files" "$ppc_kept" "$PPC_FOLDERS" "$IA_FILES" "$FREE_MB"

    if [ "$4" = enduser ]; then
        [ "$FREE_MB" -ge "$MIN_FREE_ENDUSER_MB" ] ||
            die "$what: only $FREE_MB MB would be free on this end-user disk; at least $MIN_FREE_ENDUSER_MB MB are needed, because Copland writes about 70 MB of memory files at the first start and with less room programs cannot open. Leave programs off the end-user disks with --enduser-skip-ppc (see --help)."
    else
        [ "$FREE_MB" -ge "$MIN_FREE_MB" ] ||
            die "$what: only $FREE_MB MB would be free on this disk; at least $MIN_FREE_MB MB are needed"
    fi
    cp --reflink=auto -- "$d/done.img" "$target" || die "$what: cannot put the disk into the package"
    rm -rf -- "$d"
}

# ------------------------------------------------------------------ inputs, continued

EMU=$REPO/third_party/dingusppc/build/bin/dingusppc
SEEDS=$REPO/build/b2s_stress_env/golden
need "$EMU"
[ -x "$EMU" ] || die "not a program: $EMU"
need "$SEEDS/nvram.bin"
need "$SEEDS/pram.bin"
need "$SCRIPTS/copland_play_launcher.sh"

for m in $MACHINES; do
    [ -d "$ENDUSER/$m" ] || die "no $m/ folder in $ENDUSER"
    img=$(one "$ENDUSER/$m" 'Copland_*_EndUser_*.img') || exit 1
    txt=$(one "$ENDUSER/$m" 'Copland_*_EndUser_build.txt') || exit 1
    need "$img"
    need "$txt"
    dev=$REPO/assets/disk-images/$(golden_name "$m")
    need "$dev"
    rom=$(find_rom "$m") || exit 1
    need "$rom"
    starts_itself "$img" || die "$img does not start by itself: it is not an end-user disk"
    if starts_itself "$dev"; then die "$dev starts by itself: it is not a developer image"; fi
    case $m in pm7500) word=7500 ;; pmg3dt) word=G3 ;; pm7100) word=7100 ;; esac
    grep -q "^machine:.*$word" "$txt" || die "$txt is not for $m"
    { grep -q "^built:" "$txt" && grep -q "^patch files:" "$txt"; } || die "$txt lacks its built: or patch files: line"
done

if [ "$TESTERS" = 1 ]; then
    need "$PPC_IMAGE"
    need "$IA_IMAGE"
    need "$REPO/$P68K_REL"
    need "$REPO/$BUSPROBE_REL"
    need "$T68K"
    need "$TTREE"
    PPC_IMAGE=$(readlink -f -- "$PPC_IMAGE")
    IA_IMAGE=$(readlink -f -- "$IA_IMAGE")
fi

# copland_play comes from the last commit; its own sources must not differ from it, unless the
# caller asks for them (--uncommitted-play). GIT_OPTIONAL_LOCKS=0: this checkout is shared.
git_read() { GIT_OPTIONAL_LOCKS=0 git -C "$REPO" "$@"; }
COMMIT=$(git_read rev-parse HEAD) || die "git rev-parse failed"
# shellcheck disable=SC2086 # PLAY_DIRS is a list
changed=$(git_read status --porcelain -uall -- $PLAY_DIRS) || die "git status failed"
[ -z "$changed" ] || [ "$UNCOMMITTED" = 1 ] ||
    die "uncommitted changes in copland_play or its library, so the package would not be the
latest local version. Commit them, or give --uncommitted-play to build with them:
$changed"
# shellcheck disable=SC2086
play_diff_sum() {
    s=$(git_read diff --no-ext-diff --no-textconv --no-color --binary "$COMMIT" -- $PLAY_DIRS | sha256sum) ||
        die "git diff failed"
    printf '%s\n' "${s%% *}"
}

# ------------------------------------------------------------------ build copland_play

mkdir -p -- "$WORK" || die "cannot create $WORK"
exec 7>>"$WORK/.lock"
flock -n 7 || die "another run of this script is working in $WORK"

# put SOURCE DESTINATION - a copy that shares disk space where the file system can; follows links
put() {
    { mkdir -p -- "$(dirname -- "$2")" && cp -L --reflink=auto -- "$1" "$2"; } || die "cannot copy $1"
}
sum() { s=$(sha256sum <"$1") || die "cannot read $1"; printf '%s\n' "${s%% *}"; }

NEW=$OUT.new-$$
OLD=$OUT.old-$$
SCRATCH=$WORK/scratch.$$
cleanup() {
    [ ! -d "$NEW" ] || rm -rf -- "$NEW"
    [ ! -d "$SCRATCH" ] || rm -rf -- "$SCRATCH"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

[ "$TESTERS" = 0 ] || prepare_testers # fails before the long build when a source is wrong

rm -rf -- "$WORK/src" "$WORK/cmake"
mkdir -p -- "$WORK/src" || die "cannot create $WORK/src"
git -C "$REPO" archive --format=tar -o "$WORK/src.tar" "$COMMIT" || die "git archive failed"
tar -x -f "$WORK/src.tar" -C "$WORK/src" || die "cannot unpack the sources"
rm -f -- "$WORK/src.tar"

PLAY_SOURCE=committed
PLAY_EXTRA=
if [ -n "$changed" ]; then
    diff_sum=$(play_diff_sum) || exit 1
    for p in $PLAY_DIRS; do
        { rm -rf -- "$WORK/src/$p" && cp -R -- "$REPO/$p" "$WORK/src/$p"; } || die "cannot copy $p"
    done
    [ "$diff_sum" = "$(play_diff_sum)" ] || die "copland_play or its library changed while it was copied; run again"
    PLAY_SOURCE="committed plus uncommitted changes in tools/host/copland_play, tools/host/libcoplandhost"
    PLAY_EXTRA="
copland_play_diff_sha256=$diff_sum"
    # shellcheck disable=SC2086
    untracked=$(git_read ls-files --others --exclude-standard -- $PLAY_DIRS | tr '\n' ' ')
    [ -z "$untracked" ] || PLAY_EXTRA="$PLAY_EXTRA
copland_play_untracked_files=$untracked"
fi

set -- copland_play
[ "$TESTERS" = 0 ] || set -- "$@" goldenpatch hfscheck
printf '%s: building %s from commit %s%s\n' "$PROG" "$*" "$COMMIT" \
    "$([ -z "$changed" ] || printf ' plus uncommitted copland_play changes')"
cmake -S "$WORK/src" -B "$WORK/cmake" -DCMAKE_BUILD_TYPE=Release -DCOPLAND_BUILD_TESTS=OFF \
    >"$WORK/build.log" 2>&1 || die "cmake failed; see $WORK/build.log"
cmake --build "$WORK/cmake" --target "$@" >>"$WORK/build.log" 2>&1 ||
    die "the build failed; see $WORK/build.log"
built_bin() {
    b=$WORK/cmake/tools/host/$1
    [ -f "$b" ] || b=$WORK/cmake/bin/$1
    printf '%s\n' "$b"
}
PLAY_BIN=$(built_bin copland_play)
need "$PLAY_BIN"
if [ "$TESTERS" = 1 ]; then
    GOLDENPATCH_BIN=$(built_bin goldenpatch)
    HFSCHECK_BIN=$(built_bin hfscheck)
    need "$GOLDENPATCH_BIN"
    need "$HFSCHECK_BIN"
fi

# ------------------------------------------------------------------ put the package together

mkdir -p -- "$(dirname -- "$OUT")" || die "cannot create the folder above $OUT"
mkdir -- "$NEW" || die "cannot create $NEW"

put "$PLAY_BIN" "$NEW/payload/bin/copland_play"
put "$WORK/src/tools/scripts/emu_slot.sh" "$NEW/payload/bin/emu_slot.sh"
put "$SCRIPTS/copland_play_launcher.sh" "$NEW/Copland Play"
chmod 755 "$NEW/payload/bin/copland_play" "$NEW/payload/bin/emu_slot.sh" "$NEW/Copland Play" || die "chmod failed"

hashes=
images=
build_lines=
free_lines=
for m in $MACHINES; do
    name=$(golden_name "$m")
    img=$(one "$ENDUSER/$m" 'Copland_*_EndUser_*.img') || exit 1
    txt=$(one "$ENDUSER/$m" 'Copland_*_EndUser_build.txt') || exit 1
    for ed in enduser developer; do
        root=$NEW/payload/$ed
        if [ "$ed" = enduser ]; then src=$img; else src=$REPO/assets/disk-images/$name; fi
        dst=$root/assets/disk-images/$name
        put "$src" "$dst"
        h=$(sum "$dst") || exit 1
        [ "$h" = "$(sum "$src")" ] || die "$src changed while it was copied; run again"
        if [ "$ed" = enduser ]; then
            want=$(sed -n 's/^SHA-256: *//p' "$txt" | head -n 1)
            [ "$want" = "$h" ] || die "$img does not match the SHA-256 in $txt"
        fi
        if [ "$TESTERS" = 1 ]; then
            hashes="$hashes
base_sha256_${ed}_$m=$h"
            chmod u+w "$dst" || die "chmod failed"
            add_testers "$dst" "$ed-$m" "$m" "$ed"
            if [ "$ed" = enduser ]; then
                starts_itself "$dst" || die "$ed-$m no longer starts by itself"
            elif starts_itself "$dst"; then
                die "$ed-$m now starts by itself"
            fi
            free_lines="$free_lines
free_mb_${ed}_$m=$FREE_MB"
            h=$(sum "$dst") || exit 1
        fi
        chmod 444 "$dst" || die "chmod failed"
        hashes="$hashes
sha256_${ed}_$m=$h"
        images="$images$h"
        put "$(find_rom "$m")" "$root/assets/rom/$(rom_name "$m")"
    done
    hashes="$hashes
sha256_rom_$m=$(sum "$NEW/payload/enduser/assets/rom/$(rom_name "$m")")"
    built=$(sed -n 's/^built: *//p' "$txt" | head -n 1)
    patches=$(sed -n 's/^patch files: *//p' "$txt" | head -n 1)
    maxram=$(sed -n 's/^memory:.*sized for at most \([0-9][0-9]*\) MB.*/\1/p' "$txt" | head -n 1)
    build_lines="$build_lines
enduser_${m}_built=$built
enduser_${m}_patch_files=$patches
maxram_$m=$maxram"
done

for ed in enduser developer; do
    root=$NEW/payload/$ed
    put "$EMU" "$root/third_party/dingusppc/build/bin/dingusppc"
    chmod 755 "$root/third_party/dingusppc/build/bin/dingusppc" || die "chmod failed"
    put "$SEEDS/nvram.bin" "$root/build/b2s_stress_env/golden/nvram.bin"
    put "$SEEDS/pram.bin" "$root/build/b2s_stress_env/golden/pram.bin"
done

now=$(date +%s)
PACKAGED=$(date -d "@$now" +%Y-%m-%dT%H:%M:%S%z)
shown=$(date -d "@$now" '+%Y-%m-%d %H:%M')
short=$(printf '%s' "$images" | sha256sum | cut -c1-8)
ID=$(date -d "@$now" +%Y%m%d-%H%M%S)-$short

LABEL_GIVEN=$LABEL # recorded for --refresh; empty means the default is derived again

# The default label names the newest "Bn batch N" commit, but only when no developer image is newer
# than that commit (a newer image would belong to work the history does not name yet).
if [ -z "$LABEL" ]; then
    LABEL="packaged $shown"
    batch=$(git -C "$REPO" log --format='%ct %s' | grep -m 1 '^[0-9]* B[0-9]* batch [0-9]*:')
    if [ -n "$batch" ]; then
        ct=${batch%% *}
        rest=${batch#* }
        newer=0
        for m in $MACHINES; do
            [ "$(stat -L -c %Y -- "$REPO/assets/disk-images/$(golden_name "$m")")" -le "$ct" ] || newer=1
        done
        stage=${rest%% *}
        number=${rest#* batch }
        number=${number%%:*}
        if [ "$newer" = 0 ]; then
            case $stage in B4) stage='B4 Appalachia' ;; esac
            LABEL="Beta $stage, batch $number, packaged $shown"
        fi
    fi
fi

tester_lines='
testers=none
testers_enduser_skipped_ppc='
if [ "$TESTERS" = 1 ]; then
    # the 68K script read these two from their own places, not from the snapshot
    [ "$(sum "$REPO/$P68K_REL")" = "$P68K_SHA" ] || die "$P68K_REL changed during the run; run again"
    [ "$(sum "$REPO/$BUSPROBE_REL")" = "$BUSPROBE_SHA" ] || die "$BUSPROBE_REL changed during the run; run again"
    tester_lines="
testers=68k,ppc,ia
testers_enduser_skipped_ppc=$SKIP_PPC
testers_source_sha256_68k=$P68K_SHA
testers_source_sha256_buserrprobe=$BUSPROBE_SHA
testers_source_sha256_ppc=$PPC_SHA
testers_source_sha256_ia=$IA_SHA$free_lines"
fi

# What the launcher's --refresh needs to run this same build again. These are paths of this machine,
# made absolute above; VERSION.txt stays in the package, which never leaves the machine.
rebuild_testers=no
[ "$TESTERS" = 0 ] || rebuild_testers=yes
rebuild_lines="
rebuild_repo=$REPO
rebuild_enduser=$ENDUSER
rebuild_testers=$rebuild_testers
rebuild_ppc_image=$PPC_IMAGE
rebuild_ia_image=$IA_IMAGE
rebuild_enduser_skip_ppc=$SKIP_PPC
rebuild_alias=$ALIAS
rebuild_label=$LABEL_GIVEN"

cat >"$NEW/VERSION.txt" <<EOF || die "cannot write VERSION.txt"
$MARKER
id=$ID
label=$LABEL
packaged=$PACKAGED
repo_commit=$COMMIT
copland_play_source=$PLAY_SOURCE$PLAY_EXTRA$hashes
sha256_dingusppc=$(sum "$NEW/payload/enduser/third_party/dingusppc/build/bin/dingusppc")
sha256_copland_play=$(sum "$NEW/payload/bin/copland_play")$build_lines$tester_lines$rebuild_lines
EOF

cat >"$NEW/README.txt" <<EOF || die "cannot write README.txt"
Copland Play
$LABEL

KEEP THIS FOLDER ON THIS MACHINE. It holds Apple's files (system software and ROMs).
Do not share it and do not commit it.

What it is
  The newest local Copland (D11E4) and the emulator, in one folder, started by one program.

How to start it
  Run "Copland Play" in this folder, or the link (alias) made for it, or double-click it.
  It asks which Mac. Options:
    --machine pm7500|pmg3dt|pm7100   do not ask
    --developer                      developer images
    --refresh [--enduser FOLDER]     build this package again from the latest work
    --ram MB   --fresh   --skip-disk-check   --version   --where   --remove-old-disks   --help

Two editions
  End-user (default): the disks a user would get. They start by themselves.
  The 7500 and the G3 restart once by themselves the first time.
  Developer: the developer images; the program answers the debugger for you.

Disks and logs
  They are kept in ~/.local/share/copland-play-package/$ID/
  (under \$XDG_DATA_HOME when that is set). Your changes on a disk stay there.
  A newly built package starts from fresh disks.
  Remove the disks of older packages:  "Copland Play" --remove-old-disks

Build the package again after new work
  Choose "Refresh the disks from the latest work…" where it asks which Mac, or run
    "Copland Play" --refresh [--enduser <folder with pm7500/ pmg3dt/ pm7100/>]
  It runs the command below with the folders this package was built from, after asking.
  The refreshed package starts from fresh disks.
  By hand, in the repository folder:
    sh tools/scripts/make_play_package.sh --out <package folder> \\
       --enduser <folder with pm7500/ pmg3dt/ pm7100/> --alias <path of the link> --force
  For the tester programs add: --testers --ppc-image <image> --ia-image <image>
  and --enduser-skip-ppc "<names>" to leave programs off the end-user disks.
EOF
if [ "$TESTERS" = 1 ]; then
    cat >>"$NEW/README.txt" <<EOF || die "cannot write README.txt"

Tester programs on the disks
  All six disks (both editions, all three Macs) also hold:
  - the 68K comparison set from System 7.5.5: "ClarisWorks 4.0 Folder", "HyperCard 2.3",
    "MacDraw Pro Folder", "TeachText" and "BusErrProbe" at the top of the disk; Disinfectant,
    Lemmings, ResEdit and TattleTech in "Test Programs"; the Claris system files in "Mac OS Folder".
  - "PPC Testers": PowerPC programs, $PPC_FOLDERS folders.
  - "IA Testers": 7 programs.
  Some of the PPC Testers do not load or run on Copland yet: Internet Explorer 5.1.7, WhatRoute,
  WorldText and Sherlock 2 do not load, Outlook Express 5 starts and stops ("requires Mac OS 8.1"),
  and StuffIt Expander 6 and DropStuff 6 need Carbon.
EOF
    if [ -n "$SKIP_PPC" ]; then
        cat >>"$NEW/README.txt" <<EOF || die "cannot write README.txt"

  The end-user disks leave out these PPC Testers:
    $(printf '%s' "$SKIP_PPC" | sed 's/:/, /g')
  They do not load on Copland yet, and the disk needs the room for the memory files Copland writes
  at its first start (about 70 MB). The developer disks have all of them.
EOF
    fi
fi

if [ -d "$OUT" ]; then
    mv -- "$OUT" "$OLD" || die "cannot move the old package aside"
    mv -- "$NEW" "$OUT" || { mv -- "$OLD" "$OUT"; die "cannot put the new package in place; the old one is back"; }
    rm -rf -- "$OLD"
else
    mv -- "$NEW" "$OUT" || die "cannot put the package in place"
fi

if [ -n "$ALIAS" ]; then
    { rm -f -- "$ALIAS" && ln -s -- "$OUT/Copland Play" "$ALIAS"; } || die "the package is made, but the link $ALIAS failed"
fi

printf '%s: made %s\n  %s\n  id %s\n' "$PROG" "$OUT" "$LABEL" "$ID"
if [ "$TESTERS" = 1 ]; then
    printf '  free space per disk:\n'
    sed -n 's/^free_mb_\([^=]*\)=\(.*\)$/    \1  \2 MB/p' "$OUT/VERSION.txt"
fi
[ -z "$ALIAS" ] || printf '  link %s\n' "$ALIAS"
