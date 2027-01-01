#!/bin/sh
# hfs_sets.sh - build and copy file sets on classic Mac disk images (hfsutils; ADR-0009, replaces
# five Python tools). Forks and Finder info travel as MacBinary. No emulator may be using any image.
#
#   copy-tree SRC.img SRC_FOLDER DST.img DST_PARENT   copy a folder between first HFS partitions;
#       Mac paths ending ':' (":Test Programs:ResEdit 2.1.3:" ":Test Programs:")
#   programs [--machine pm7500|pmg3dt] [--out PATH] [--golden PATH]
#       the B3 comparison programs (plan B3-NATIVE-CMP-01 §1) from the PowerPC 7.5.5 reference and
#       BusErrProbe on a COPY of a Copland image (Rule 15)
#   import     copy "68K Test Programs" (S755_TEST_PROGRAMS=) onto the 7.5.5 reference disk
#       (TARGET_IMG=, or s755_reference.img in S755_PPC_WORK=), under ":Test Programs:"
#   floppy-set OUT.img FLOPPY.raw...     one SCSI disk with one HFS partition per floppy (for
#       installers that ask for each floppy by name); drivers from the pristine reference disk
#   update-volume OUT.img FLOPPY.raw...  one volume in Apple's CD install layout (Installer of
#       floppy 1 at the root, one folder per floppy), then as floppy-set (VOLNAME=, SIZE_MB=)
#
# Sources are read from copies: hmount writes to the image it mounts.
set -eu
export LC_ALL=C

die() { printf 'hfs_sets: %s\n' "$*" >&2; exit 1; }
usage() { sed -n '2,/^# Sources/s/^# \{0,1\}//p' "$0" >&2; exit 2; }

REPO=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd -P)
PPC_WORK=${S755_PPC_WORK:-$REPO/build/s755_reference}
W=$(mktemp -d "${TMPDIR:-/tmp}/hfs_sets.XXXXXX")
trap 'rm -rf -- "$W"' EXIT
trap 'exit 130' INT TERM HUP
mkdir "$W/home"

# an hfsutils command with its state in a private folder
mac() { HOME=$W/home "$@" || die "failed: $*"; }
mkdir_soft() { HOME=$W/home hmkdir "$1" 2>/dev/null || :; }
roman() { printf '%s' "$1" | iconv -f UTF-8 -t MACINTOSH; }
utf8() { printf '%s' "$1" | iconv -f MACINTOSH -t UTF-8; }
private_copy() { cp -L --reflink=auto -- "$1" "$2" && chmod u+w -- "$2" || die "cannot copy $1"; }
same_file() { [ "$1" -ef "$2" ] || [ "$(readlink -m -- "$1")" = "$(readlink -m -- "$2")" ]; }

# walk FOLDER STORE - depth first, in hls order; one line per item in STORE/list (folders end ':');
# the MacBinary copy of the file on line N is STORE/N. SKIP: names left out at the volume root.
SKIP=
walk() {
    listing=$(mac hls -a -1 -F "$1")
    printf '%s\n' "$listing" | while IFS= read -r e; do
        case $e in '') continue ;; *\*) e=${e%\*} ;; esac
        if [ "$1" = : ]; then case $SKIP in *"|$e|"*) continue ;; esac fi
        printf '%s\n' "$1$e" >>"$2/list"
        case $e in
        *:) walk "$1$e" "$2" ;;
        *) mac hcopy -m "$1$e" "$2/$(($(wc -l <"$2/list")))" ;;
        esac
    done
}

# collect PATH STORE - a file, or a folder (ends ':') with everything in it, from the mounted volume
collect() {
    mkdir "$2"
    printf '%s\n' "$1" >"$2/list"
    case $1 in *:) walk "$1" "$2" ;; *) mac hcopy -m "$1" "$2/1" ;; esac
}

# put_tree STORE SRC DST [root] - write a collected folder as DST on the mounted volume; with
# "root", the folder's own files also go to the volume root. MKDIR: command that makes a folder.
MKDIR='mac hmkdir'
put_tree() {
    n=0
    while IFS= read -r p; do
        n=$((n + 1))
        rel=${p#"$2"}
        t=$3$rel
        case $p in
        *:) $MKDIR "${t%:}" ;;
        *)
            mac hcopy -m "$1/$n" "${t%:*}:"
            case ${4:-}:$rel in root:*:*) ;; root:*) mac hcopy -m "$1/$n" : ;; esac
            ;;
        esac
    done <"$1/list"
}

count() { grep -c "$@" || :; }

# -------------------------------------------------------------- copy-tree

copy_tree() {
    [ $# -eq 4 ] || usage
    src=$(roman "$2")
    dst=$(roman "$4")
    case $src in *:) ;; *) die "SRC_FOLDER must end with ':'" ;; esac
    top=${src%:}
    top=${top##*:}
    private_copy "$1" "$W/src.img"
    mac hmount "$W/src.img" 1 >/dev/null
    collect "$src" "$W/tree"
    mac humount
    mac hmount "$3" 1 >/dev/null
    put_tree "$W/tree" "$src" "$dst$top:"
    mac humount
    printf '%s: %s files, %s folders\n' "$(utf8 "$top")" "$(count -v ':$' "$W/tree/list")" \
        $(($(count ':$' "$W/tree/list") - 1))
}

# -------------------------------------------------------------- programs

# "source|destination folder" on the PowerPC reference and on Copland. Left out: installers and disk
# images, Glider PRO, After Dark, SoundMaster (owner, 2026-12-02), aliases, MacsBug.
program_list() {
    for n in 'ClarisWorks 4.0 Folder' 'HyperCard 2.3' 'MacDraw Pro Folder'; do echo ":$n:|:"; done
    for n in 'Disinfectant 3.7.1' 'Lemmings 1.5.2' 'ResEdit 2.1.3' 'TattleTech 2.84ƒ'; do
        echo ":Test Programs:$n:|:Test Programs:"
    done
    echo ':System Folder:Claris:|:Mac OS Folder:'
    echo ':TeachText|:'
    for n in 'Apple Modem Tool' 'Claris Kermit Tool' 'Screen Posters' 'Serial Tool' 'TTY Tool' \
        'Text Preview' 'Text Tool' 'VT102 Tool' 'XMODEM Tool'; do
        echo ":System Folder:Extensions:$n|:Mac OS Folder:Extensions:"
    done
    for n in 'Arial MT Cn Lt' 'Bodoni MT Ultra Bold' 'Gill Sans Condensed Bold' 'Klang MT' \
        'New Berolina MT' 'Old English Text MT' 'Script MT Bold'; do
        echo ":System Folder:Fonts:$n|:Mac OS Folder:Fonts:"
    done
    for n in 'Claris Fonts' 'FileMaker Prefs' 'Screen Posters Prefs'; do
        echo ":System Folder:Preferences:$n|:Mac OS Folder:Preferences:"
    done
}

programs() {
    machine=pm7500 out='' golden=''
    while [ $# -ge 2 ]; do
        case $1 in
        --machine) machine=$2 ;;
        --out) out=$2 ;;
        --golden) golden=$2 ;;
        *) usage ;;
        esac
        shift 2
    done
    [ $# -eq 0 ] || usage
    case $machine in
    pm7500) promoted=$REPO/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img ;;
    pmg3dt) promoted=$REPO/assets/disk-images/copland_b3_piedmont_256mb_gossamer.img ;;
    *) usage ;;
    esac
    out=${out:-$REPO/build/compare/copland_b3_programs_$machine.img}
    golden=${golden:-$promoted}
    ref=$REPO/build/s755_reference/s755_reference_programs_v1.img
    probe=$REPO/build/busprobe/BusErrProbe.bin
    mkdir -p -- "$(dirname -- "$out")"
    if same_file "$out" "$golden" || same_file "$out" "$promoted"; then
        die "Refusing to write the golden image (Rule 15)"
    fi
    for p in "$golden" "$ref" "$probe"; do [ -e "$p" ] || die "missing: $p"; done

    private_copy "$ref" "$W/ref.img"
    mac hmount "$W/ref.img" 1 >/dev/null
    program_list | iconv -f UTF-8 -t MACINTOSH >"$W/plan"
    k=0
    while IFS='|' read -r src dst; do
        k=$((k + 1))
        collect "$src" "$W/p$k"
    done <"$W/plan"
    mac humount
    rm -- "$W/ref.img"

    private_copy "$golden" "$out"
    mac hmount "$out" 1 >/dev/null
    mac hmkdir ':Test Programs'
    mac hmkdir ':BusErrProbe'
    mac hcopy -m "$probe" ':BusErrProbe:'
    k=0 files=0
    while IFS='|' read -r src dst; do
        k=$((k + 1))
        files=$((files + $(count -v ':$' "$W/p$k/list")))
        case $src in
        *:)
            top=${src%:}
            put_tree "$W/p$k" "$src" "$dst${top##*:}:"
            ;;
        *) mac hcopy -m "$W/p$k/1" "$dst" ;;
        esac
    done <"$W/plan"
    free=$(mac hvol | grep free)
    mac humount
    sha=$(sha256sum <"$out")
    printf '%s: %s files from %s + BusErrProbe; %s; sha256 %s\n' "$(readlink -f -- "$out")" \
        "$files" "${ref##*/}" "$free" "${sha%% *}"
}

# -------------------------------------------------------------- binary helpers

bytes() { od -An -v -tu1 -j "$2" -N "$3" "$1"; } # FILE OFFSET COUNT, decimal
# be FILE OFFSET COUNT - a big-endian number
be() {
    v=0
    for b in $(bytes "$@"); do v=$((v * 256 + b)); done
    echo "$v"
}
part() { tail -c +$(($2 + 1)) "$1" | head -c "$3"; } # FILE OFFSET COUNT
poke() { dd of="$1" bs=1 seek="$2" conv=notrunc status=none; } # FILE OFFSET <data
u8() { for b in "$@"; do printf "\\$(printf %03o $((b & 255)))"; done; }
u32() { for x in "$@"; do u8 $((x >> 24)) $((x >> 16)) $((x >> 8)) "$x"; done; }
size_of() { stat -L -c %s -- "$1"; }
pad() { cat "$1"; head -c $((($2 - $(size_of "$1") % $2) % $2)) /dev/zero; } # FILE MULTIPLE

# -------------------------------------------------------------- import

# macbinary NAME FINFO FLAGS DATA RSRC OUT - MacBinary II; FINFO holds type and creator
macbinary() {
    h=$W/header
    head -c 128 /dev/zero >"$h"
    printf '%s' "$1" | head -c 63 >"$W/name"
    u8 "$(size_of "$W/name")" | poke "$h" 1
    poke "$h" 2 <"$W/name"
    head -c 8 "$2" | poke "$h" 65
    u8 $(($3 >> 8)) | poke "$h" 73
    u32 "$(size_of "$4")" "$(size_of "$5")" | poke "$h" 83
    u8 "$3" | poke "$h" 101
    u8 129 129 | poke "$h" 122
    crc=0
    for b in $(bytes "$h" 0 124); do # CRC-16/XMODEM
        crc=$((crc ^ (b << 8)))
        for i in 1 2 3 4 5 6 7 8; do crc=$((((crc << 1) ^ ((crc >> 15) * 0x1021)) & 0xFFFF)); done
    done
    u8 $((crc >> 8)) "$crc" | poke "$h" 124
    { cat "$h"; pad "$4" 128; pad "$5" 128; } >"$6"
}

# roman_host NAME - a host file name in MacRoman, a character it lacks (also a decomposed accent's second
# half, or a byte that is no UTF-8) as '?', as Python's errors='replace' did; the rest of the name is kept
roman_host() {
    if out=$(roman "$1" 2>/dev/null); then
        printf %s "$out"
        return
    fi
    ch=
    for x in $(printf %s "$1" | od -An -v -tx1) end; do
        case $x in
        [89ab]?) ch="$ch $x" ;;
        *)
            if [ -n "$ch" ]; then
                c=$(for b in $ch; do printf "\\$(printf %03o $((0x$b)))"; done)
                if out=$(roman "$c" 2>/dev/null); then printf %s "$out"; else printf '?'; fi
            fi
            ch=$x
            ;;
        esac
    done
}
mac_name() { if [ "$1" = 'Icon ' ]; then printf 'Icon\r'; else roman_host "$1"; fi; }
log() { printf '%s\n' "$*" >>"$W/log"; }

# host_tree HOSTDIR DEST - AppleDouble pairs, MacBinary and plain files into folder DEST
host_tree() {
    [ -d "$1" ] && [ -r "$1" ] || die "missing: $1" # ls fails unseen in the pipe below
    mkdir_soft "$2"
    ls -A -- "$1" | while IFS= read -r e; do
        p=$1/$e
        if [ -d "$p" ]; then
            name=$(mac_name "$e")
            host_tree "$p" "$2$name:"
            continue
        fi
        : >"$W/rsrc"
        printf '????????\0\0' >"$W/finfo"
        data=$p
        case $e in
        *.rsrc) # resource fork and Finder info (AppleDouble)
            [ "$(be "$p" 0 4)" = $((0x00051607)) ] || continue
            head -c 16 /dev/zero >"$W/finfo"
            n=$(be "$p" 24 2)
            i=0
            while [ "$i" -lt "$n" ]; do
                at=$((26 + 12 * i))
                case $(be "$p" "$at" 4) in
                2) part "$p" "$(be "$p" $((at + 4)) 4)" "$(be "$p" $((at + 8)) 4)" >"$W/rsrc" ;;
                9) part "$p" "$(be "$p" $((at + 4)) 4)" "$(be "$p" $((at + 8)) 4)" >"$W/finfo" ;;
                esac
                i=$((i + 1))
            done
            e=${e%.rsrc}
            data=$1/$e
            [ -e "$data" ] || data=/dev/null
            flags=$(be "$W/finfo" 8 2)
            ;;
        *)
            [ ! -e "$p.rsrc" ] || continue # goes with its sidecar
            flags=0
            case $(printf %s "$e" | tr A-Z a-z) in
            *.dsk | *.iso) continue ;; # whole disks are imported separately
            *.txt | *.md5) printf 'TEXTttxt' >"$W/finfo" ;;
            esac
            case $e in
            *.bin)
                if [ "$(be "$p" 0 1)" = 0 ] && [ "$(size_of "$p")" -gt 128 ] &&
                    [ "$(part "$p" 65 4 | tr -d '\200-\377' | wc -c)" -eq 4 ]; then
                    mac hcopy -m "$p" "$2"
                    log "macbinary $(utf8 "$2")$e"
                    continue
                fi
                ;;
            esac
            ;;
        esac
        macbinary "$(mac_name "$e")" "$W/finfo" "$flags" "$data" "$W/rsrc" "$W/x.bin"
        mac hcopy -m "$W/x.bin" "$2"
        codes=
        case $p in *.rsrc) # type/creator, read as Latin-1
            codes=" ($({ head -c 4 "$W/finfo"; printf /; part "$W/finfo" 4 4; } | tr -d '\0' |
                iconv -f LATIN1 -t UTF-8))" ;;
        esac
        log "file $(utf8 "$2")$e$codes"
    done
}

# copy_volume IMG DEST - every file of an HFS volume into DEST on the target (which is left mounted)
copy_volume() {
    volumes=$((volumes + 1))
    mac humount
    mac hmount "$1" >/dev/null
    SKIP='|Desktop DB|Desktop DF|'
    collect : "$W/vol$volumes"
    mac humount
    mac hmount "$target" 1 >/dev/null
    MKDIR=mkdir_soft
    put_tree "$W/vol$volumes" : "$2"
    n=${1##*/}
    log "volume $n -> $(utf8 "$2") ($(count -v ':$' "$W/vol$volumes/list") files)"
}

import() {
    [ $# -eq 0 ] || usage
    from=${S755_TEST_PROGRAMS:-$REPO/../68K Test Programs}
    target=$(readlink -m -- "${TARGET_IMG:-$PPC_WORK/s755_reference.img}")
    : >"$W/log"
    volumes=0
    mac hmount "$target" 1 >/dev/null
    root=':Test Programs:'
    mkdir_soft "$root"

    # ready to run, then installers (only staged; run inside the Mac later)
    host_tree "$from/MacsBug 6.5.4a1" "${root}MacsBug 6.5.4a1:"
    host_tree "$from/TattleTech 2.84ƒ" "$root$(roman 'TattleTech 2.84ƒ'):"
    mkdir "$W/disinfectant"
    cp -- "$from/Disinfectant371.bin" "$W/disinfectant/"
    host_tree "$W/disinfectant" "${root}Disinfectant 3.7.1:"
    host_tree "$from/After Dark 3.0d" "${root}After Dark 3.0d (installer):"
    host_tree "$from/hc-23-addmo-ii/HyperCard-2.3" "${root}HyperCard 2.3 (installer):"

    # Disk Copy 4.2 images: the image file, and its contents
    for label in 'ResEdit' 'SoundMaster 1.8.5'; do
        mkdir "$W/$label"
        cp -- "$from/$label.img" "$from/$label.img.rsrc" "$W/$label/"
        host_tree "$W/$label" "$root$label (disk image):"
        img=$from/$label.img
        if [ "$(size_of "$img")" -ge 84 ] && [ "$(be "$img" 82 2)" = 256 ]; then
            part "$img" 84 "$(be "$img" 64 4)" >"$W/$label.raw"
            copy_volume "$W/$label.raw" "$root$label:"
        else
            log "WARNING $label.img: not a Disk Copy 4.2 image; contents not extracted"
        fi
    done

    # raw HFS disks
    private_copy "$from/lemmings_1_5_2/Lemmings_1_5_2.dsk" "$W/Lemmings_1_5_2.dsk"
    copy_volume "$W/Lemmings_1_5_2.dsk" "${root}Lemmings 1.5.2:"
    private_copy "$from/Glider Pro.dsk" "$W/Glider Pro.dsk"
    copy_volume "$W/Glider Pro.dsk" "${root}Glider PRO:"
    host_tree "$from/lemmings_1_5_2" "${root}Lemmings 1.5.2:" # about.txt etc.

    mac humount
    cp -- "$W/log" "$(dirname -- "$target")/import_log.txt"
    tail -n 40 "$W/log"
    echo "$(($(wc -l <"$W/log"))) log lines"
}

# -------------------------------------------------------------- floppy-set, update-volume

# Layout: the Driver Descriptor Map, partition map entries 1-4 and the driver partitions of the
# reference disk (blocks 0..703), then one Apple_HFS partition per floppy, byte for byte.
floppy_set() {
    [ $# -ge 1 ] || usage
    out=$1
    shift
    ref=$PPC_WORK/s755_reference_pristine_7.5.5.img
    for p in "$ref" "$@"; do
        [ -f "$p" ] || die "missing: $p"
        ! same_file "$out" "$p" || die "Refusing to write an input image (Rule 15)"
    done
    img=$W/disk
    head -c $((704 * 512)) "$ref" >"$img"
    [ "$(head -c 2 "$img")" = ER ] || die "reference disk has no DDM"
    for i in 1 2 3 4 5; do part "$img" $((i * 512)) 512 >"$W/entry$i"; done
    [ "$(part "$W/entry5" 48 9)" = Apple_HFS ] || die "unexpected reference partition map"
    head -c $((63 * 512)) /dev/zero | dd of="$img" bs=512 seek=1 conv=notrunc status=none
    nmap=$((4 + $#))
    for i in 1 2 3 4; do
        u32 "$nmap" | poke "$W/entry$i" 4
        poke "$img" $((i * 512)) <"$W/entry$i"
    done
    start=704 k=5
    for fl in "$@"; do
        [ "$(part "$fl" 1024 2)" = BD ] || die "$fl: no HFS MDB"
        len=$(be "$fl" 1060 1) # drVN (Pascal string)
        name=$(part "$fl" 1061 "$len")
        blocks=$((($(size_of "$fl") + 511) / 512))
        cp "$W/entry5" "$W/entry"
        u32 "$nmap" "$start" "$blocks" | poke "$W/entry" 4
        { printf '%s' "$name"; head -c $((32 - len)) /dev/zero; } | poke "$W/entry" 16
        u32 0 "$blocks" | poke "$W/entry" 80
        poke "$img" $((k * 512)) <"$W/entry"
        pad "$fl" 512 >>"$img"
        echo "partition $k: $(utf8 "$name") at $start, $blocks blocks"
        start=$((start + blocks)) k=$((k + 1))
    done
    u32 $(($(size_of "$img") / 512)) | poke "$img" 4 # DDM sbBlkCount
    cp -- "$img" "$out"
    echo "$out $(size_of "$out")"
}

update_volume() {
    [ $# -ge 2 ] || usage
    out=$1
    shift
    total=0
    for fl in "$@"; do
        [ -f "$fl" ] || die "missing: $fl"
        ! same_file "$out" "$fl" || die "Refusing to write an input image (Rule 15)"
        total=$((total + $(size_of "$fl")))
    done
    mb=${SIZE_MB:-0}
    [ "$mb" -ne 0 ] || mb=$((total * 3 / 1048576 + 4))
    vol=$W/vol.raw
    truncate -s "${mb}M" "$vol"
    mac hformat -l "${VOLNAME:-System 7.5.5 Update}" "$vol" >/dev/null
    mac humount
    k=0
    SKIP='|Desktop DB|Desktop DF|Desktop|'
    for fl in "$@"; do
        k=$((k + 1))
        private_copy "$fl" "$W/floppy$k.raw"
        mac hmount "$W/floppy$k.raw" >/dev/null
        info=$(mac hvol)
        name=$(printf '%s\n' "$info" | sed -n 's/^Volume name is "\(.*\)".*/\1/p')
        printf '%s' "$name" >"$W/name$k"
        collect : "$W/f$k"
        mac humount
    done
    mac hmount "$vol" >/dev/null
    k=0 also=root
    for fl in "$@"; do
        k=$((k + 1))
        name=$(cat "$W/name$k")
        put_tree "$W/f$k" : ":$name:" "$also"
        also=
        echo "$(utf8 "$name") $(($(wc -l <"$W/f$k/list") - 1)) items"
    done
    mac humount
    floppy_set "$out" "$vol"
}

[ $# -ge 1 ] || usage
command=$1
shift
case $command in
copy-tree) copy_tree "$@" ;;
programs) programs "$@" ;;
import) import "$@" ;;
floppy-set) floppy_set "$@" ;;
update-volume) update_volume "$@" ;;
*) usage ;;
esac
