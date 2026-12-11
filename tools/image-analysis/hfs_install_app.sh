#!/bin/sh
# hfs_install_app.sh — install MacBinary II files into a folder of a Copland HFS disk image.
#
# POSIX sh port of hfs_install_app.py (ADR-0009 Phase 1, 2026-12-11); same behaviour and output.
# Rule 15: the source image is never modified; the result is written to --out (a copy), unless
# --in-place is given. Uses hfsutils (hmount / hcopy -m / hls / humount) with HOME pointed at a
# temporary directory, so hfsutils' current-volume file (~/.hcwd) never touches the user's home.
#
# usage: hfs_install_app.sh --src IMG (--out OUT | --in-place) [--folder FOLDER] [--partition N] FILE.bin...
#   --folder     HFS path of the destination folder (default ":Mac OS Folder:Startup Items:")
#   --partition  HFS partition number for hmount (default 1)
# Prints the destination folder's "hls -l" listing. Exit status is non-zero on any failure.
set -eu

src='' out='' inplace=0 folder=":Mac OS Folder:Startup Items:" part=1
usage() { echo "usage: $0 --src IMG (--out OUT | --in-place) [--folder F] [--partition N] FILE.bin..." >&2; exit 2; }
while [ $# -gt 0 ]; do
    case $1 in
        --src) [ $# -ge 2 ] || usage; src=$2; shift 2 ;;
        --out) [ $# -ge 2 ] || usage; out=$2; shift 2 ;;
        --in-place) inplace=1; shift ;;
        --folder) [ $# -ge 2 ] || usage; folder=$2; shift 2 ;;
        --partition) [ $# -ge 2 ] || usage; part=$2; shift 2 ;;
        --) shift; break ;;
        -*) usage ;;
        *) break ;;
    esac
done
[ -n "$src" ] && [ $# -ge 1 ] || usage
[ -f "$src" ] || { echo "$0: source image not found: $src" >&2; exit 1; }

abspath() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd -P)" "$(basename "$1")"); }
src=$(abspath "$src")
if [ -z "$out" ]; then
    [ "$inplace" = 1 ] || { echo "Refusing in-place write without --in-place or a distinct --out (Rule 15)" >&2; exit 1; }
    out=$src
else
    out=$(abspath "$out")
    if [ "$out" = "$src" ] && [ "$inplace" != 1 ]; then
        echo "Refusing src == dst without explicit --in-place (Rule 15)" >&2; exit 1
    fi
fi
for f in "$@"; do [ -f "$f" ] || { echo "$0: file not found: $f" >&2; exit 1; }; done
[ "$out" = "$src" ] || cp "$src" "$out"

HOME=$(mktemp -d "${TMPDIR:-/tmp}/hfs_install_.XXXXXX")
export HOME
cleanup() { humount >/dev/null 2>&1 || true; rm -rf "$HOME"; }
trap cleanup EXIT INT TERM
hmount "$out" "$part" >/dev/null
for f in "$@"; do
    hcopy -m "$(abspath "$f")" "$folder"
done
hls -l "$folder"
