#!/bin/sh
# check_lwip_notice.sh [--stored|--built|--all] ROOT
#   The notice file the network group installs (config/notices/third_party_notices.txt) must name every copyright
#   holder of the lwIP files that really go into the shipping build (make net-ship).
#   config/notices/lwip_used_files.txt lists those files (one path per line, below third_party/lwip/2.2.1, sorted).
#   --stored  always checked. Against the pristine files in third_party/lwip/2.2.1:
#               1. every listed file exists, the list is sorted and has no repeats;
#               2. the lines under "carry these copyright lines:" in the notice are EXACTLY the copyright lines
#                  ("Copyright (c) ...", names without e-mail addresses) found in the listed files;
#               3. every copyright line of every listed file is in the notice text (each miss is named with its file);
#               4. every licence wording of a listed file (from "Redistribution and use" or "The authors hereby grant" to
#                  the end of the disclaimer, white space and comment marks ignored) is in the notice text;
#               5. the notice has no e-mail address and no CR (the asset has LF; the disk text gets CR, see stage4b.c).
#   --built   the list again, derived from the .d files that `make net-ship` leaves in build/net_ship (-MMD): the files
#             below .../lwip_patched/. When there are no .d files (not built, or built before -MMD) it says so loudly and
#             exits 77 (CTest: SKIPPED), never 0. A difference to the stored list is a FAIL (refresh the list:
#             `sh tests/net/wire/check_lwip_notice.sh --derive .`, then the notice text, the pins in stage4b.c).
#   --derive  prints the list derived from the .d files (for the refresh).
set -eu
mode=${1:---all}
case "$mode" in --stored|--built|--derive|--all) shift ;; *) mode=--all ;; esac
root=${1:-.}
list="$root/config/notices/lwip_used_files.txt"
notice="$root/config/notices/third_party_notices.txt"
lwip="$root/third_party/lwip/2.2.1"
tmp=${TMPDIR:-/tmp}/lwipnotice.$$
mkdir -p "$tmp"
trap 'rm -rf "$tmp"' EXIT
fail=0
bad() { echo "FAIL  $*"; fail=1; }
command -v cmp >/dev/null 2>&1 || { echo "FAIL  cmp is not installed (package diffutils): nothing was compared"; exit 1; }

# the copyright lines of the files given on stdin (paths below $lwip), emails and trailing blanks removed
copylines() {
    while read -r f; do tr -d '\r' < "$lwip/$f"; done | grep -i -o 'copyright (c).*' |
        sed -e 's/ *<[^>]*>//' -e 's/[ 	]*$//' | LC_ALL=C sort -u
}
# the used files from the .d files of the shipping build
derive() {
    find "$root/build/net_ship" -name '*.d' 2>/dev/null | while read -r d; do cat "$d"; done |
        tr -s ' \\' '\n\n' | grep '/lwip_patched/' | sed 's#.*/lwip_patched/##' | LC_ALL=C sort -u
}
# a licence block of a file as one line of single-spaced words (comment marks removed)
norm() {
    tr -d '\r' | sed -e 's/^[ 	]*\(\*\|\/\/\|#\)\{0,1\}//' | tr -s ' 	\n' '   ' | sed -e 's/ $//'
}
blocks() { # file -> the licence blocks, one per line, comment marks removed, single-spaced
    tr -d '\r' < "$1" | awk '
        /Redistribution and use in source and binary forms|The authors hereby grant permission/ { on = 1; t = "" }
        on { l = $0; sub(/^[ \t]*(\*|\/\/|#)?[ \t]*/, "", l); t = t " " l }
        on && /SUCH DAMAGE\./ { on = 0; gsub(/[ \t]+/, " ", t); sub(/^ /, "", t); sub(/ $/, "", t); print t }'
}

stored() {
    [ -f "$list" ] && [ -f "$notice" ] || { bad "$list or $notice is missing"; return; }
    [ -d "$lwip/src" ] || { bad "$lwip is missing"; return; }
    n=$(grep -c . "$list" || true)
    [ "$n" -gt 0 ] || { bad "$list is empty"; return; }
    LC_ALL=C sort -u "$list" | cmp -s - "$list" || bad "$list is not sorted or has repeated lines"
    while read -r f; do [ -f "$lwip/$f" ] || bad "listed file $f is not in third_party/lwip/2.2.1"; done < "$list"
    [ $fail -eq 0 ] || return
    copylines < "$list" > "$tmp/used.txt"
    # (2) the list in the notice: the lines between the heading and the next empty line
    tr -d '\r' < "$notice" | awk '
        /carry these copyright lines:$/ { h = 1; next }
        h == 1 && /^$/ { if (n) exit; next }
        h == 1 { n++; sub(/^  /, ""); print }' | LC_ALL=C sort -u > "$tmp/listed.txt"
    [ -s "$tmp/listed.txt" ] || bad "the notice has no list of copyright lines (a line ending 'carry these copyright lines:')"
    if ! cmp -s "$tmp/used.txt" "$tmp/listed.txt"; then
        bad "the copyright lines in the notice differ from those of the files in $list:"
        diff "$tmp/used.txt" "$tmp/listed.txt" | sed 's/^/        /' | head -20
        echo "        ( < = in a used file, not in the notice; > = in the notice, in no used file )"
    fi
    # (3) every line of every file, with the file's name
    while read -r f; do
        echo "$f" | copylines | while read -r l; do
            grep -F -q -- "$l" "$notice" || echo "FAIL  $f: \"$l\" is not in the notice text"
        done
    done < "$list" > "$tmp/miss.txt"
    if [ -s "$tmp/miss.txt" ]; then cat "$tmp/miss.txt"; fail=1; fi
    # (4) the licence wordings
    norm < "$notice" > "$tmp/notice.norm"
    while read -r f; do
        blocks "$lwip/$f" | while read -r b; do
            [ -n "$b" ] || continue
            printf '%s' "$b" > "$tmp/b.txt"
            awk -v b="$(cat "$tmp/b.txt")" 'BEGIN { RS = "\001" } index($0, b) { found = 1 } END { exit !found }' "$tmp/notice.norm" ||
                echo "FAIL  $f: its licence wording is not in the notice text"
        done
    done < "$list" > "$tmp/miss2.txt"
    if [ -s "$tmp/miss2.txt" ]; then sort -u "$tmp/miss2.txt"; fail=1; fi
    # (5)
    if grep -q '@' "$notice"; then bad "the notice has an e-mail address:"; grep -n '@' "$notice" | head -3; fi
    if grep -q "$(printf '\r')" "$notice"; then bad "the notice asset has CR line ends (it has LF; the disk text gets CR)"; fi
    [ $fail -ne 0 ] || echo "PASS  the notice names every copyright line of the $n lwIP files of the build and their licence wordings"
}

built() {
    nd=$(find "$root/build/net_ship" -name '*.d' 2>/dev/null | wc -l)
    if [ "$nd" -eq 0 ]; then
        echo "SKIP (LOUD)  no .d files in build/net_ship: the used lwIP files were NOT derived from a build."
        echo "             Run 'make net-ship' (needs a PowerPC cross compiler; it leaves the .d files) to check the list."
        exit 77
    fi
    derive > "$tmp/derived.txt"
    [ -s "$tmp/derived.txt" ] || { bad "the $nd .d files name no file below lwip_patched"; return; }
    if cmp -s "$tmp/derived.txt" "$list"; then
        echo "PASS  config/notices/lwip_used_files.txt is the list of the lwIP files of the build ($(wc -l < "$list" | tr -d ' ') files, from $nd .d files)"
    else
        bad "config/notices/lwip_used_files.txt differs from the files the build uses (from $nd .d files):"
        diff "$list" "$tmp/derived.txt" | sed 's/^/        /' | head -20
        echo "        ( < = stored list only, > = used by the build only )"
    fi
}

case "$mode" in
--stored) stored ;;
--built) built ;;
--derive) derive ;;
--all) stored; rc=0; ( built ) || rc=$?; [ $rc -eq 0 ] || [ $rc -eq 77 ] || fail=1
       [ $rc -eq 77 ] && echo "SKIP (loud)  build not checked" ;;
esac
[ $fail -eq 0 ] || exit 1
