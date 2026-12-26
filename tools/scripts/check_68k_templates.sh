#!/bin/sh
# check_68k_templates.sh -- fail when someone adds a hand-encoded 68K code template to C (68K toolchain, B4).
#
# 68K code belongs in a .s file that the build assembles and turns into a header (Makefile, m68k_stub;
# tools/mac68k/stub2h). This script counts, outside comments, the hex literals in the C sources that are 68K
# control-flow opcodes, which nearly every piece of 68K code contains:
#   4E75 rts, 4E73 rte, 4E74 rtd, 4E56 link a6, 4E5E unlk a6, 4E90/4E91 jsr (a0)/(a1), 4ED0/4ED1 jmp (a0)/(a1),
#   4EB9 jsr abs.l, 4EF9 jmp abs.l
# as a 16-bit literal (0x4E75), in either half of a 32-bit one (0x4E754E71), or as two byte literals
# (0x4E, 0x75). Every file's count must equal its allow-list entry below (0 when it has none). It does not see
# code without any of these opcodes, or words written in decimal.
#
# usage: check_68k_templates.sh [ROOT]     (ROOT defaults to the repository; POSIX sh and awk)
set -eu
ROOT=${1:-$(cd "$(dirname "$0")/../.." && pwd)}

# <count> <file> -- reason. Add an entry only when the literal is not a template that a .s file could hold.
allow() {
    cat <<'LIST'
1 source/copland/system/blue_box_68k_exception_vectors.c one RTS word (kRTS) for the OS trap table filled at start-up
5 tests/unit/test_goldenpatch_rsrc_guard.c independent transcription of goldenpatch's patch bytes (the test's purpose); two are the PowerPC code offset 0x4E74
1 tests/unit/test_osdispatch.c a deliberately wrong descriptor magic value
4 tests/unit/test_stub2h.c stub2h's test input and expected header text
4 tools/host/goldenpatch/stage4b.c commtoolbox_new_tail (FBB-15), patch bytes pinned by SHA-256; not yet moved to .s; one is the PowerPC code offset 0x4E74
LIST
}

# Prints "<count> <file>" for every C source under ROOT that has at least one opcode literal.
scan() {
    (cd "$1" && for d in source include tests tools; do
        [ -d "$d" ] && find "$d" -type f \( -name '*.c' -o -name '*.h' -o -name '*.inc' \)
    done; :) | LC_ALL=C sort | while IFS= read -r f; do
        LC_ALL=C awk -v name="$f" '
function hit(v) { return v ~ /^(4E75|4E73|4E74|4E56|4E5E|4E90|4E91|4ED0|4ED1|4EB9|4EF9)$/ }
{
    line = $0; out = ""
    while (line != "") {
        if (inc) {
            i = index(line, "*/")
            if (!i) line = ""; else { line = substr(line, i + 2); inc = 0 }
        } else {
            i = index(line, "/*"); j = index(line, "//")
            if (j && (!i || j < i)) { out = out substr(line, 1, j - 1); line = "" }
            else if (i) { out = out substr(line, 1, i - 1) " "; line = substr(line, i + 2); inc = 1 }
            else { out = out line; line = "" }
        }
    }
    while (match(out, /0[xX][0-9a-fA-F]+/)) {
        v = toupper(substr(out, RSTART + 2, RLENGTH - 2)); out = substr(out, RSTART + RLENGTH)
        if (length(v) == 2) { total += hit(prev v); prev = v; continue }
        prev = ""
        if (length(v) == 4) total += hit(v)
        else if (length(v) == 8) total += hit(substr(v, 1, 4)) + hit(substr(v, 5, 4))
    }
}
END { if (total) print total " " name }' "$1/$f"
    done
}

# Self-test: a template as words, as a long and as bytes is counted; comments are not.
SELF=$(mktemp -d "${TMPDIR:-/tmp}/check68k.XXXXXX")
trap 'rm -f "$SELF/source/t.c"; rmdir "$SELF/source" "$SELF"' EXIT
mkdir "$SELF/source"
cat > "$SELF/source/t.c" <<'T'
/* 0x4E75 in a comment
 * 0x4EF9 */ static const uint16_t a[2] = { 0x7000, 0x4E75 };  // 0x4EB9
static const uint32_t b = 0x4E904E75u;
static const uint8_t c[4] = { 0x4E, 0xF9, 0x00, 0x00 };
T
got=$(scan "$SELF")
if [ "$got" != "4 source/t.c" ]; then
    echo "check_68k_templates: self-test failed (got '$got')" >&2
    exit 1
fi

found=$(scan "$ROOT")
bad=$({ allow | awk '{ print "A " $1 " " $2 }'; printf '%s\n' "$found" | awk 'NF { print "F " $1 " " $2 }'; } |
    awk '$1 == "A" { want[$3] = $2; all[$3] = 1 } $1 == "F" { have[$3] = $2; all[$3] = 1 }
         END { for (f in all) if (want[f] + 0 != have[f] + 0)
                   printf "  %s: %d 68K opcode literal(s), %d allowed\n", f, have[f] + 0, want[f] + 0 }')
if [ -n "$bad" ]; then
    echo "check_68k_templates: FAIL" >&2
    printf '%s\n' "$bad" >&2
    echo "  Put 68K code in a .s file and generate its header (Makefile m68k_stub, tools/mac68k/stub2h)," >&2
    echo "  or change the allow-list in tools/scripts/check_68k_templates.sh and give the reason." >&2
    exit 1
fi
echo "68K template check PASS: no hand-encoded 68K template outside the allow-list."
