#!/bin/sh
# check_elf2pef_old_new.sh — "default mode did not change" gate for tools/host/elf2pef.
#
# Builds every PEF that has an elf2pef manifest and a built ELF object with TWO elf2pef binaries, a
# reference one (default: tools/host/elf2pef/elf2pef.c as it stood at git ref $OLD_REF, compiled here
# against libcoplandhost) and the current one, and compares the results with cmp (byte for byte,
# nothing masked: SOURCE_DATE_EPOCH is pinned so the PEF timestamp is the same) plus sha256 and the
# one-line report each tool prints. Manifests that use the "code_pointers"/"tvect_pointers" keys are
# listed as NEW-KEY (the reference tool does not know them); manifests whose ELF is not built are a
# loud SKIP. Exit status 0 only if nothing differs and at least one PEF was compared.
#
# usage (from the repository root):
#   tools/host/check_elf2pef_old_new.sh [new elf2pef] [build dir of libcoplandhost.a]
#     new elf2pef   default build/Release/tools/host/elf2pef
#     build dir     default build/Release (needs tools/host/libcoplandhost.a)
# environment:
#   OLD_REF=<git ref>        reference revision of elf2pef.c (default: the last revision before the
#                            code_pointers mode, 0da9384~1)
#   OLD_ELF2PEF=<path>       use this binary as the reference instead (skips the compile)
#   WORK=<dir>               scratch folder (default: a temporary one, removed afterwards)
#   CC=<compiler>            C compiler for the reference build (default cc)
# The ELF objects come from `make pef` (config/pef/*, templates) and from the guest/probe/net build
# scripts (tests/*/build*.sh, source/copland/{nettest,kprobe,net/otmod}/*.mk).
set -eu

NEW=${1:-build/Release/tools/host/elf2pef}
BLD=${2:-build/Release}
OLD_REF=${OLD_REF:-0da9384~1}
CC=${CC:-cc}
[ -x "$NEW" ] || { echo "new elf2pef not found at $NEW (build it: make build)" >&2; exit 2; }
[ -d tools/host/elf2pef ] || { echo "run from the repository root" >&2; exit 2; }

if [ -n "${WORK:-}" ]; then
    TMP=$WORK
    mkdir -p "$TMP"
else
    TMP=$(mktemp -d "${TMPDIR:-/tmp}/elf2pef_oldnew.XXXXXX")
    trap 'rm -rf "$TMP"' EXIT INT TERM
fi

OLD=${OLD_ELF2PEF:-}
if [ -z "$OLD" ]; then
    LIB=$BLD/tools/host/libcoplandhost.a
    [ -f "$LIB" ] || { echo "$LIB not found (build it: make build)" >&2; exit 2; }
    mkdir -p "$TMP/old"
    git show "$OLD_REF:tools/host/elf2pef/elf2pef.c" > "$TMP/old/elf2pef_old.c" || { echo "cannot read elf2pef.c at $OLD_REF" >&2; exit 2; }
    "$CC" -std=c99 -O1 -w -Itools/host/libcoplandhost/include "$TMP/old/elf2pef_old.c" "$LIB" -lm -o "$TMP/old/elf2pef_old" \
        || { echo "cannot compile the reference elf2pef" >&2; exit 2; }
    OLD=$TMP/old/elf2pef_old
fi
echo "reference: ${OLD_ELF2PEF:-$OLD_REF}  ($(sha256sum "$OLD" | cut -c1-16))   current: $NEW"

SOURCE_DATE_EPOCH=1700000000
export SOURCE_DATE_EPOCH

# Manifest copy whose "out_pef" points into folder $2 (manifests keep "out_pef" on one line).
retarget() {
    sed "s|\"out_pef\"[[:space:]]*:[[:space:]]*\"[^\"]*\"|\"out_pef\": \"$2/$(basename "$(sed -n 's/.*"out_pef"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$1")")\"|" "$1" > "$3"
}

checked=0 failed=0 skipped=0 newkey=0
for m in $(grep -rl '"out_pef"' --include=*.json . 2>/dev/null | sed 's|^\./||' | grep -v '^build/\|/build/\|^third_party/\|^\.git/' | sort); do
    elf=$(sed -n 's/.*"elf"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$m")
    name=$(echo "$m" | tr '/.' '__')
    if grep -qE '"(code_pointers|tvect_pointers)"' "$m"; then
        echo "NEW-KEY $m (uses code_pointers/tvect_pointers: the reference tool has no such mode)"
        newkey=$((newkey + 1))
        continue
    fi
    if [ ! -f "$elf" ]; then
        echo "SKIP  $m (ELF $elf not built)"
        skipped=$((skipped + 1))
        continue
    fi
    mkdir -p "$TMP/o/$name" "$TMP/n/$name"
    retarget "$m" "$TMP/o/$name" "$TMP/o/$name.json"
    retarget "$m" "$TMP/n/$name" "$TMP/n/$name.json"
    o_rc=0 n_rc=0
    "$OLD" "$TMP/o/$name.json" > "$TMP/o/$name.log" 2>&1 || o_rc=$?
    "$NEW" "$TMP/n/$name.json" > "$TMP/n/$name.log" 2>&1 || n_rc=$?
    if [ "$o_rc" -ne "$n_rc" ]; then
        echo "FAIL  $m: exit status differs (reference $o_rc, current $n_rc)"
        failed=$((failed + 1))
        continue
    fi
    if [ "$o_rc" -ne 0 ]; then
        if cmp -s "$TMP/o/$name.log" "$TMP/n/$name.log"; then
            echo "OK    $m: both tools refuse it with the same message"
            checked=$((checked + 1))
        else
            echo "FAIL  $m: both refuse it, messages differ"
            failed=$((failed + 1))
        fi
        continue
    fi
    o=$(ls "$TMP/o/$name"/*.pef) n=$(ls "$TMP/n/$name"/*.pef)
    if cmp -s "$o" "$n" && cmp -s "$TMP/o/$name.log" "$TMP/n/$name.log"; then
        echo "OK    $m -> $(basename "$n")  $(wc -c < "$n" | tr -d ' ') B  sha256 $(sha256sum "$n" | cut -c1-16)"
        checked=$((checked + 1))
    else
        echo "FAIL  $m: output differs"
        cmp "$o" "$n" || true
        diff "$TMP/o/$name.log" "$TMP/n/$name.log" || true
        failed=$((failed + 1))
    fi
done
echo "elf2pef old/new: $checked identical, $failed different, $skipped skipped (ELF missing), $newkey new-key (not comparable)"
[ "$failed" -eq 0 ] && [ "$checked" -gt 0 ]
