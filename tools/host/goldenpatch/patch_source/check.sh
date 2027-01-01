#!/bin/sh
# Checks that every *.S file in this folder assembles to exactly the words in the C array it documents.
#   check.sh                                  all files (blocks are "# ARRAY" or "# BUILT", see README.md)
#   check.sh --file X.S                       one file (any path; FILE in its markers is relative to goldenpatch/)
#   check.sh --dump NAME FUNC FILE BASE CPU [VAR=VALUE...]
#                                             disassemble an array (starting point for authors); FUNC "-" = file scope
# Exit: 0 all match, 1 a failure, 2 wrong use, 77 skipped (cross binutils missing). PPC_PREFIX, M68K_PREFIX, CC.
# The block format is described in README.md.
set -u
LC_ALL=C
export LC_ALL

HERE=$(cd "$(dirname "$0")" && pwd) || exit 1
GP=$(cd "$HERE/.." && pwd) || exit 1
if [ -n "${PPC_PREFIX:-}" ]; then
    PPC=$PPC_PREFIX
elif command -v powerpc64-linux-gnu-as > /dev/null 2>&1; then
    PPC=powerpc64-linux-gnu-
else
    PPC=powerpc-linux-gnu- # Ubuntu
fi
M68K=${M68K_PREFIX:-m68k-linux-gnu-}
CC=${CC:-cc}

T=$(mktemp -d) || exit 1
trap 'rm -rf "$T"' EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM

usage() {
    printf '%s\n' "usage: check.sh [--file X.S | --dump NAME FUNC FILE BASE CPU [VAR=VALUE...]]" >&2
    exit 2
}

# ---------------------------------------------------------------- C source handling

# Writes $1 without its comments (line numbers kept); strings and character constants are left alone.
strip_comments() {
    awk '
    {
        if (!inc && index($0, "/") == 0) { print; next }
        if (inc && index($0, "*/") == 0) { print ""; next }
        out = ""; n = length($0); q = ""
        for (i = 1; i <= n; i++) {
            c = substr($0, i, 1); two = substr($0, i, 2)
            if (inc) { if (two == "*/") { inc = 0; i++; out = out " " } continue }
            if (q != "") {
                out = out c
                if (c == "\\") { out = out substr($0, i + 1, 1); i++ } else if (c == q) q = ""
                continue
            }
            if (two == "/*") { inc = 1; i++; continue }
            if (two == "//") break
            if (c == "\"" || c == "\047") q = c
            out = out c
        }
        print out
    }' "$1"
}

# All #define lines (with their continuation lines) of stripped sources.
collect_defines() {
    awk '/^[ \t]*#[ \t]*define[ \t]/ { d = 1 } d { print; if ($0 !~ /\\[ \t]*$/) d = 0 }' "$@"
}

# prepare FILE: cache the stripped source and the defines of it and of its local headers; sets SRC and DEF.
prepare() {
    key=$(printf '%s' "$1" | tr -c 'A-Za-z0-9._-' '_')
    SRC=$T/src_$key
    DEF=$T/def_$key
    [ -f "$SRC" ] && return 0
    [ -f "$GP/$1" ] || return 1
    strip_comments "$GP/$1" > "$SRC"
    : > "$DEF"
    for h in $(sed -n 's/^#include "\([A-Za-z0-9_]*\.h\)".*/\1/p' "$GP/$1"); do
        if [ -f "$GP/$h" ]; then
            strip_comments "$GP/$h" > "$T/hdr"
            collect_defines "$T/hdr" >> "$DEF"
        fi
    done
    collect_defines "$SRC" >> "$DEF"
}

# For every request "<key> <name> <function or -> <occurrence>" in file $1, finds the declaration of the array in
# $SRC and the enums it needs, and writes "TYPE <element type>" and that C text to $T/found.<key>. A request that
# fails gets $T/found.<key>.err instead: 3 no such function, 4 no such array.
find_arrays() {
    awk -v deffile="$DEF" -v dir="$T" '
    function ids(s, set,    w) {
        gsub(/"([^"\\]|\\.)*"/, " ", s)
        while (match(s, /[A-Za-z0-9_]+/)) {
            w = substr(s, RSTART, RLENGTH); s = substr(s, RSTART + RLENGTH)
            if (w !~ /^[0-9]/) set[w] = 1
        }
    }
    function one(key, name, func_, nth,    lo, hi, i, j, k, n, re, type, seen, decl, first, d, depth, done, s, c,
                 used, add, in_e, grew, w, e, t, out) {
        out = dir "/found." key
        lo = 1; hi = NR
        if (func_ != "-") {
            lo = 0
            re = "^[A-Za-z_].*[ *]" func_ "[ \t]*\\("
            for (i = 1; i <= NR && !lo; i++) {
                if (!index(line[i], func_) || line[i] !~ re) continue
                for (j = i; j <= NR; j++) {
                    if (index(line[j], "{")) { lo = i; break }
                    if (line[j] ~ /;[ \t]*$/) break       # a prototype
                }
            }
            if (!lo) { print 3 > (out ".err"); close(out ".err"); return }
            for (hi = lo; hi < NR && line[hi] !~ /^}/; hi++) ;
        }
        type = "(uint8_t|uint16_t|uint32_t|unsigned char|ch_word_patch|ch_golden_b2s_patch|ch_golden_prepatch)[ \t]+" name "[ \t]*\\["
        if (func_ == "-") re = "^(static[ \t]+)?(const[ \t]+)?" type
        else re = "(^|[ \t])" type
        seen = 0; decl = ""
        for (i = lo; i <= hi; i++) {
            if (!index(line[i], name) || line[i] !~ re) continue
            d = ""; depth = 0; done = 0
            for (j = i; j <= hi && !done; j++) {
                s = line[j]
                d = d s "\n"
                gsub(/\047([^\047\\]|\\.)*\047/, "0", s); gsub(/"([^"\\]|\\.)*"/, "0", s)
                n = length(s)
                for (k = 1; k <= n; k++) {
                    c = substr(s, k, 1)
                    if (c == "{") depth++
                    else if (c == "}") depth--
                    else if (c == ";" && depth == 0) { done = 1; break }
                }
            }
            if (done && d ~ /=/ && ++seen == nth) { decl = d; first = line[i]; break }
        }
        if (decl == "") { print 4 > (out ".err"); close(out ".err"); return }
        match(first, /(uint8_t|uint16_t|uint32_t|unsigned char|ch_word_patch|ch_golden_b2s_patch|ch_golden_prepatch)/)
        print "TYPE " substr(first, RSTART, RLENGTH) > out

        # the identifiers the declaration uses, through the macros
        ids(decl, used)
        do {
            grew = 0
            split("", add)
            for (w in used) if (w in body) ids(body[w], add)
            for (w in add) if (!(w in used)) { used[w] = 1; grew = 1 }
        } while (grew)
        # file-scope enums and those of the function that declare one of them
        for (k = 1; k <= ne; k++) {
            i = enum_at[k]
            if (line[i] !~ /^enum/ && (func_ == "-" || i < lo || i > hi)) continue
            e = line[i] "\n"
            for (j = i; index(line[j], ";") == 0 && j < NR; ) e = e line[++j] "\n"
            split("", in_e); t = e; sub(/^[^{]*\{/, "", t); ids(t, in_e)
            for (w in in_e) if (w in used) { printf "%s", e > out; break }
        }
        printf "%s", decl > out
        close(out)
    }
    { line[NR] = $0; if ($0 ~ /^[ \t]*enum([ \t{]|$)/) enum_at[++ne] = NR }
    END {
        while ((getline s < deffile) > 0) {
            while (s ~ /\\[ \t]*$/ && (getline t < deffile) > 0) { sub(/\\[ \t]*$/, "", s); s = s t }
            sub(/^[ \t]*#[ \t]*define[ \t]+/, "", s)
            if (match(s, /^[A-Za-z0-9_]+/)) body[substr(s, 1, RLENGTH)] = substr(s, RLENGTH + 1)
        }
        while ((getline s < reqfile) > 0) { split(s, r, " "); one(r[1], r[2], r[3], r[4] + 0) }
    }' reqfile="$1" "$SRC"
}

# Where get_bytes keeps the bytes of NAME FUNC FILE LETFILE.
bytes_key() {
    printf '%s %s %s %s' "$1" "$2" "$3" "$(cat "$4")" | cksum | tr -c '0-9' '_'
}

# emit_rows KEY NAME TYPE: the C function body that writes the rows of a patch table to $T/bytes_KEY.
emit_rows() {
    printf '%s\n' "    FILE *h = fopen(\"$T/bytes_$1\", \"w\");"
    printf '%s\n' '    size_t i, k;'
    printf '%s\n' '    (void)k;'
    printf '%s\n' '    if (!h)'
    printf '%s\n' '        return 1;'
    printf '%s\n' "    for (i = 0; i < sizeof $2 / sizeof $2[0]; i++)"
    case $3 in
        ch_word_patch)
            printf '%s\n' "        fprintf(h, \"%u %x %08x %08x\\n\", (unsigned)i, (unsigned)$2[i].off, (unsigned)$2[i].old_w,"
            printf '%s\n' "                (unsigned)$2[i].new_w);"
            ;;
        ch_golden_b2s_patch)
            printf '%s\n' "        for (k = 0; k + 4 <= $2[i].len; k += 4)"
            printf '%s\n' "            fprintf(h, \"%u %x %08x %08x\\n\", (unsigned)i, (unsigned)k, be($2[i].before + k), be($2[i].after + k));"
            ;;
        *)
            printf '%s\n' "        for (k = 0; k + 4 <= $2[i].replacement_len; k += 4)"
            printf '%s\n' "            fprintf(h, \"%u %x %08x %08x\\n\", (unsigned)i, (unsigned)($2[i].offset + k), be($2[i].expected + k),"
            printf '%s\n' "                    be($2[i].replacement + k));"
            ;;
    esac
    printf '%s\n' '    return fclose(h) != 0;'
}

# extract FILE REQUESTS: REQUESTS has lines "<key> <name> <function> <occurrence> <letfile>", all for source FILE.
# Writes $T/bytes_<key> (one hex byte a line) and $T/bytes_<key>.bin for all of them with ONE compiler run.
# Returns 1, with the compiler's messages in $T/cc.err, if that program does not compile.
extract() {
    prepare "$1" || return 2
    rm -f "$T"/found.*
    find_arrays "$2"
    : > "$T/calls"
    {
        printf '%s\n' '#include <stddef.h>'
        printf '%s\n' '#include <stdint.h>'
        printf '%s\n' '#include <stdio.h>'
        case $1 in
            golden_b2s.c) printf '%s\n' "#include \"$GP/golden_b2s.h\"" ;;
            golden_prepatches.c) printf '%s\n' "#include \"$GP/golden_prepatches.h\"" ;;
        esac
        cat "$DEF"
        cat <<'C'
typedef struct ch_word_patch {
    uint32_t off, old_w, new_w;
} ch_word_patch;
static unsigned be(const uint8_t *p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
static int put(const char *hex, const char *bin, const void *data, size_t n, size_t size)
{
    FILE *h = fopen(hex, "w"), *f = fopen(bin, "wb");
    size_t i;
    int k;
    if (!h || !f)
        return 1;
    for (i = 0; i < n; i++) {
        uint32_t v = size == 1 ? ((const uint8_t *)data)[i] : size == 2 ? ((const uint16_t *)data)[i]
                                                                        : ((const uint32_t *)data)[i];
        for (k = (int)size - 1; k >= 0; k--) {
            unsigned b = (unsigned)(v >> (8 * k)) & 255u;
            fprintf(h, "%02x\n", b);
            fputc((int)b, f);
        }
    }
    return (fclose(h) != 0) | (fclose(f) != 0);
}
C
        while read -r key name func nth let; do
            [ -f "$T/found.$key" ] || continue
            type=$(sed -n '1s/^TYPE //p' "$T/found.$key")
            cat "$let"
            printf '%s\n' "static int ps_get_$key(void)"
            printf '%s\n' '{'
            sed 1d "$T/found.$key"
            case $type in
                ch_*) emit_rows "$key" "$name" "$type" ;;
                *)
            printf '%s\n' "    return put(\"$T/bytes_$key\", \"$T/bytes_$key.bin\", $name,"
            printf '%s\n' "               sizeof $name / sizeof($type), sizeof($type));"
                    ;;
            esac
            printf '%s\n' '}'
            awk '$1 == "#define" { sub(/\(.*/, "", $2); print "#undef " $2 }' "$let"
            printf '%s\n' "    r |= ps_get_$key();" >> "$T/calls"
        done < "$2"
        printf '%s\n' 'int main(void)'
        printf '%s\n' '{'
        printf '%s\n' '    int r = 0;'
        cat "$T/calls"
        printf '%s\n' '    return r;'
        printf '%s\n' '}'
    } > "$T/get.c"
    "$CC" -std=c99 -w -o "$T/get" "$T/get.c" 2> "$T/cc.err" || return 1
    "$T/get"
}

# get_bytes NAME FUNC FILE LETFILE: the array as big-endian bytes, one hex byte a line, in $BYTES (binary:
# $BYTES.bin). On failure returns 1 with the reason in WHY. NAME may be name@2 for the second one in a function.
get_bytes() {
    g_name=${1%@*}
    g_nth=1
    case $1 in *@*) g_nth=${1##*@} ;; esac
    key=$(bytes_key "$1" "$2" "$3" "$4")
    BYTES=$T/bytes_$key
    [ -f "$BYTES" ] && return 0
    prepare "$3" || { WHY="no source file $3"; return 1; }
    BYTES=$T/bytes_$(bytes_key "$1" "$2" "$3" "$4")
    key=${BYTES##*/bytes_}
    printf '%s\n' "$key $g_name $2 $g_nth $4" > "$T/req1"
    extract "$3" "$T/req1"
    status=$?
    if [ -f "$T/found.$key.err" ]; then
        case $(cat "$T/found.$key.err") in
            3) WHY="array not found: no function $2 in $3" ;;
            *) WHY="array not found in $3 (in $2)" ;;
        esac
        return 1
    fi
    if [ "$status" -ne 0 ] || [ ! -f "$BYTES" ]; then
        WHY="cannot compile the initializer (a value only known at run time? use # LET):
$(grep -m3 'error' "$T/cc.err")"
        rm -f "$BYTES"
        return 1
    fi
}

# Extracts all arrays of all blocks at once, one compiler run a source file. What fails here is tried again
# one by one by get_bytes, which also says why.
prefetch() {
    : > "$T/all"
    for h in "$T"/f*/b*.head; do
        [ -f "$h" ] || continue
        read -r _ kind name _ func _ cfile _ < "$h"
        { [ "$kind" = ARRAY ] || [ "$kind" = TABLE ]; } && [ -n "$cfile" ] || continue
        case $cfile in *[!A-Za-z0-9._/-]*) continue ;; esac
        let=${h%.head}.let
        nth=1
        case $name in *@*) nth=${name##*@} ;; esac
        printf '%s\n' "$cfile $(bytes_key "$name" "$func" "$cfile" "$let") ${name%@*} $func $nth $let" >> "$T/all"
    done
    for cfile in $(cut -d' ' -f1 "$T/all" | sort -u); do
        awk -v f="$cfile" '$1 == f && !seen[$2]++ { print $2, $3, $4, $5, $6 }' "$T/all" > "$T/req"
        extract "$cfile" "$T/req" || rm -f "$T"/bytes_*
    done
}

# ---------------------------------------------------------------- assembling

tool_missing() { # CPU
    case $1 in
        ppc) p=$PPC ;;
        m68k) p=$M68K ;;
        *) return 1 ;;
    esac
    for t in as ld nm objcopy objdump; do
        command -v "$p$t" > /dev/null 2>&1 || { MISSING=$p$t; return 0; }
    done
    return 1
}

skip() {
    printf '%s\n' "************************************************************" >&2
    printf '%s\n' "*** SKIP: patch_source was NOT checked: $MISSING not found" >&2
    printf '%s\n' "*** (install the cross binutils, or set PPC_PREFIX / M68K_PREFIX)" >&2
    printf '%s\n' "************************************************************" >&2
    exit 77
}

# assemble CPU BASE IN.s DEFSYMFILE: writes $T/out.bin, from BASE up to the end of the source. A BASE that is not
# word aligned (68K) is reached by padding in front; the end label cuts off the padding the assembler adds.
assemble() {
    rm -f "$T/out.o" "$T/out.elf" "$T/out.full" "$T/out.bin"
    syms=
    while read -r s; do syms="$syms --defsym $s"; done < "$4"
    case $1 in
        ppc) p=$PPC; aflags="-a32 -mppc -mbig"; emu=elf32ppc ;;
        *) p=$M68K; aflags="-m68020"; emu=m68kelf ;;
    esac
    pad=$(($2 % 4))
    : > "$T/pad.s"
    [ "$pad" -eq 0 ] || printf '\t.text\n\t.space %s\n' "$pad" > "$T/pad.s"
    printf '\t.text\npatch_source_end:\n' > "$T/end.s"
    start=$(printf '0x%X' $(($2 - pad))) # ld reads -Ttext as hex
    # shellcheck disable=SC2086 # the flags are meant to split
    "${p}as" $aflags -o "$T/out.o" "$T/pad.s" "$3" "$T/end.s" &&
        "${p}ld" -m $emu -Ttext="$start" -e "$start" $syms -o "$T/out.elf" "$T/out.o" &&
        "${p}objcopy" -O binary -j .text "$T/out.elf" "$T/out.full" || return 1
    end=$("${p}nm" "$T/out.elf" | awk '$3 == "patch_source_end" { print $1 }')
    [ -n "$end" ] || return 1
    tail -c +$((pad + 1)) "$T/out.full" | head -c $((0x$end - $2)) > "$T/out.bin"
}

# ---------------------------------------------------------------- checking

n_ok=0
n_fail=0

fail() {
    n_fail=$((n_fail + 1))
    printf '%s\n' "FAIL $*"
}

# assemble_block LABEL NAME: assembles block $b (CPU $cpu at BASE $base) into $T/out.bin; on failure says so.
assemble_block() {
    case $base in 0x*) ;; *) fail "$1 $2: BASE must be hex (0x...)"; return 1 ;; esac
    case $cpu in ppc | m68k) ;; *) fail "$1 $2: CPU must be ppc or m68k"; return 1 ;; esac
    if [ -f "$b.empty" ]; then
        fail "$1 $2: empty block"
        return 1
    fi
    if ! assemble "$cpu" "$base" "$b.s" "$b.sym" 2> "$T/as.err"; then
        fail "$1 $2: assembler or linker error (line numbers count the preamble plus the block):"
        sed 's/^/    /' "$T/as.err"
        return 1
    fi
    # PATCH_SOURCE_KEEP=directory keeps the assembled bytes, to compare them with another dump.
    [ -z "${PATCH_SOURCE_KEEP:-}" ] || cp "$T/out.bin" "$PATCH_SOURCE_KEEP/$1.$2.bin"
}

# check_built LABEL: block $b is code that the C program builds: the assembled bytes against a recorded hash.
check_built() {
    read -r _ _ name kw_in func kw_file cfile kw_base base kw_cpu cpu kw_sha want extra < "$b.head"
    if [ "$kw_in $kw_file $kw_base $kw_cpu $kw_sha" != "IN FILE BASE CPU SHA256" ] || [ -n "$extra" ] ||
        [ ${#want} -ne 64 ]; then
        fail "$1: bad marker: $(cat "$b.head")"
        return
    fi
    prepare "$cfile" || { fail "$1 $name: no source file $cfile"; return; }
    if ! grep -Eq "^[A-Za-z_].*[ *]${func}[[:space:]]*\\(" "$SRC"; then
        fail "$1 $name: no function $func in $cfile"
        return
    fi
    assemble_block "$1" "$name" || return
    # "# GAP" and "# MOVED" words assemble as zeros, so the hash is over the built bytes with those words zeroed
    left=$(awk -F_ '/^ps_gap_/ { n += $4 } END { print n + 0 }' "$b.s")
    got=$(sha256sum < "$T/out.bin" | cut -c1-64)
    size=$(($(wc -c < "$T/out.bin")))
    if [ "$got" = "$want" ]; then
        n_ok=$((n_ok + 1))
        note=
        [ "$left" -eq 0 ] || note="; $left words left out, hashed as zero"
        printf '%s\n' "ok $1 $name $size bytes (built, hash$note)"
    else
        fail "$1 $name: the $size assembled bytes have SHA256 $got, the marker says $want"
    fi
}

# check_table LABEL: block $b is the new words of a table of patches (struct ch_word_patch and the two golden tables).
# $BYTES has one line "<entry> <offset> <old> <new>" a word. Apple's old words are never printed.
check_table() {
    read -r _ _ name kw_in func kw_file cfile kw_base base kw_cpu cpu kw_words first count extra < "$b.head"
    if [ "$kw_in $kw_file $kw_base $kw_cpu" != "IN FILE BASE CPU" ] || [ -n "$extra" ] ||
        { [ -n "$kw_words" ] && { [ "$kw_words" != WORDS ] || [ -z "$count" ]; }; } || [ "$cpu" != ppc ]; then
        fail "$1: bad marker: $(cat "$b.head")"
        return
    fi
    if ! get_bytes "$name" "$func" "$cfile" "$b.let"; then
        fail "$1 $name: $WHY"
        return
    fi
    if [ "$kw_words" != WORDS ]; then
        case $cfile in golden_*) fail "$1 $name: this table needs WORDS <entry> 1"; return ;; esac
        first=0
        count=-1
    fi
    assemble_block "$1" "$name" || return
    od -An -v -tx1 "$T/out.bin" | tr -s ' ' '\n' | sed '/^$/d' > "$T/got"
    "${PPC}nm" "$T/out.elf" | awk '$3 ~ /^ps_gap_/ { print $1, $3 }' > "$T/gaps"
    : > "$T/cov"
    if res=$(awk -v base="$base" -v first="$first" -v count="$count" -v covf="$T/cov" '
        function hex(s,    i, v) {
            s = tolower(s); sub(/^0x/, "", s)
            for (i = 1; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
            return v
        }
        function die(m) { print m; bad = 1; exit 1 }
        FILENAME == ARGV[1] {
            if (count >= 0 && ($1 < first || $1 >= first + count)) next
            a = hex($2); old[a] = $3 ""; new[a] = $4 ""; have[a] = 1; entries[$1] = 1; next
        }
        FILENAME == ARGV[2] { g[++ng] = $0; next }
        { split($2, p, "_"); a = hex($1); for (j = 0; j < p[4]; j++) { kind[a + 4 * j] = p[5]; if (p[6] != "x") from[a + 4 * j] = hex(p[6]) + 4 * j } }
        END {
            if (bad) exit 1
            if (count >= 0) { for (e in entries) ne++; if (ne != count) die("WORDS " first " " count " is outside the table") }
            if (ng % 4) die("the block is not a whole number of words")
            for (i = 0; i < ng / 4; i++) {
                a = hex(base) + 4 * i
                w = g[4 * i + 1] g[4 * i + 2] g[4 * i + 3] g[4 * i + 4]
                at = sprintf("code offset 0x%X", a)
                if (kind[a] == "gap") {
                    if (have[a] && old[a] != new[a]) die("the table changes " at ", so a # GAP may not stand there")
                } else if (kind[a] == "moved") {
                    if (!have[a]) die("# MOVED at " at ", where the table has no row")
                    if ((a in from) && (!have[from[a]] || new[a] != old[from[a]]))
                        die("# MOVED at " at " is not the word that was at the FROM offset")
                    moved++
                } else {
                    if (!have[a]) die("no table row for " at " (an unchanged word must be a # GAP)")
                    if (new[a] != w) {
                        if (old[a] == new[a]) die("the table leaves " at " unchanged: use # GAP")
                        die("at " at ": the table has " new[a] ", assembled " w)
                    }
                    rows++
                }
                done[a] = 1
                print a > covf
            }
            if (count >= 0) for (a in have) if (old[a] != new[a] && !(a in done)) die(sprintf("the row at 0x%X is not in the block", a))
            printf "%d %d", ng, rows
        }' "$BYTES" "$T/got" "$T/gaps"); then
        n_ok=$((n_ok + 1))
        printf '%s\n' "ok $1 $name ${res% *} bytes (table, ${res#* } words compared)"
        if [ "$count" -lt 0 ]; then
            # remember what is covered, for the check at the end of the file
            cat "$T/cov" >> "$2/cov.${BYTES##*/}"
            printf '%s\n' "$name" > "$2/name.${BYTES##*/}"
        fi
    else
        fail "$1 $name: $res"
    fi
}

# Every changed word of a table used without WORDS must be in one of the file's blocks.
check_coverage() { # LABEL DIR
    for n in "$2"/name.*; do
        [ -f "$n" ] || continue
        k=${n##*/name.}
        left=$(awk '
            function hex(s,    i, v) {
                s = tolower(s)
                for (i = 1; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
                return v
            }
            FILENAME == ARGV[1] { cov[$1] = 1; next }
            ($3 "") != ($4 "") && !(hex($2) in cov) { printf " 0x%X", hex($2) }' "$2/cov.$k" "$T/$k")
        [ -z "$left" ] || fail "$1 $(cat "$n"): table rows in no block:$left"
    done
}

# check_block FILE.S DIR N: block N, split by split_file into DIR/bN.{s,head,sym,let}
check_block() {
    b=$2/b$3
    label=${1##*/}
    case $(awk '{ print $2; exit }' "$b.head") in
        BUILT) check_built "$label"; return ;;
        TABLE) check_table "$label" "$2"; return ;;
    esac
    read -r _ _ name kw_in func kw_file cfile kw_base base kw_cpu cpu kw_part first count extra < "$b.head"
    form="$kw_in $kw_file $kw_base $kw_cpu"
    if [ "$form" != "IN FILE BASE CPU" ] || [ -n "$extra" ] || { [ -n "$kw_part" ] && [ "$kw_part" != PART ]; } ||
        { [ "$kw_part" = PART ] && [ -z "$count" ]; }; then
        fail "$label: bad marker: $(cat "$b.head")"
        return
    fi
    if [ -f "$b.empty" ]; then
        fail "$label $name: empty block"
        return
    fi
    if ! get_bytes "$name" "$func" "$cfile" "$b.let"; then
        fail "$label $name: $WHY"
        return
    fi
    if [ "$kw_part" = PART ]; then
        total=$(($(wc -l < "$BYTES")))
        if [ "$count" -le 0 ] || [ $((first + count)) -gt "$total" ]; then
            fail "$label $name: PART $first $count is outside the array's $total bytes"
            return
        fi
        awk -v a="$first" -v n="$count" 'NR > a && NR <= a + n' "$BYTES" > "$T/want"
    else
        first=0
        cp "$BYTES" "$T/want"
    fi
    assemble_block "$label" "$name" || return
    od -An -v -tx1 "$T/out.bin" | tr -s ' ' '\n' | sed '/^$/d' > "$T/got"
    if res=$(awk -v base="$base" -v first="$first" '
        function hex(s,    i, v) {
            s = tolower(s); sub(/^0x/, "", s)
            for (i = 1; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
            return v
        }
        function word(a, n, i,    j, s) {
            for (j = i; j < i + 4; j++) s = s (j <= n ? a[j] : "--")
            return s
        }
        FILENAME == ARGV[1] { w[++nw] = $0; next }
        { g[++ng] = $0 }
        END {
            n = nw > ng ? nw : ng
            for (i = 1; i <= n; i++)
                if (i > nw || i > ng || w[i] != g[i]) {
                    at = i - 1 - (i - 1) % 4
                    printf "first difference at array byte %d, code offset 0x%X: expected %s, got %s (%d bytes expected, %d assembled)",
                        first + i - 1, hex(base) + i - 1, word(w, nw, at + 1), word(g, ng, at + 1), nw, ng
                    exit 1
                }
            print nw
        }' "$T/want" "$T/got"); then
        n_ok=$((n_ok + 1))
        printf '%s\n' "ok $label $name $res bytes"
    else
        fail "$label $name: $res"
    fi
}

# split_file FILE.S DIR: writes the blocks of the file into DIR; DIR/count says how many there are.
split_file() {
    mkdir "$2" || exit 1
    awk -v dir="$2" '
        function finish() { if (n && !code) { f = dir "/b" n ".empty"; print "" > f; close(f) } }
        /^#[ \t]*(ARRAY|BUILT|TABLE)([ \t]|$)/ {
            finish(); if (n) { close(s); close(sy); close(le) }
            n++; code = 0
            holes = $0 ~ /TABLE|BUILT/
            s = dir "/b" n ".s"; sy = dir "/b" n ".sym"; le = dir "/b" n ".let"; h = dir "/b" n ".head"
            line = $0; sub(/^#[ \t]*/, "# ", line); print line > h; close(h)
            printf "%s", pre > s; printf "%s", presym > sy; printf "%s", prelet > le
            next
        }
        /^#[ \t]*(SYM|LET)[ \t]/ {
            line = $0; sub(/^#[ \t]*/, "", line); split(line, a, /[ \t]+/); split(a[2], kv, "=")
            if (a[1] == "SYM") { if (n) print a[2] > sy; else presym = presym a[2] "\n" }
            else { d = "#define " kv[1] " " kv[2]; if (n) print d > le; else prelet = prelet d "\n" }
        }
        !n { pre = pre $0 "\n"; next }
        holes && /^[ \t]*#[ \t]*(GAP|MOVED)([ \t]|$)/ {
            line = $0; sub(/^[ \t]*#[ \t]*/, "", line); k = split(line, a, /[ \t]+/)
            words = a[2] ~ /^[0-9]+$/ ? a[2] : 1
            from = "x"; for (i = 2; i < k; i++) if (a[i] == "FROM") from = a[i + 1]
            printf "ps_gap_%d_%d_%s_%s:\n\t.skip %d\n", ++gaps, words, tolower(a[1]), from, 4 * words > s
            if (a[1] == "MOVED") code = 1
            next
        }
        { print > s; if ($0 !~ /^[ \t]*(#.*)?$/) code = 1 }
        END { finish(); print n + 0 }' "$1" > "$2/count"
}

check_file() { # FILE.S DIR
    blocks=$(cat "$2/count")
    if [ "$blocks" -eq 0 ]; then
        fail "${1##*/}: no # ARRAY, # BUILT or # TABLE block"
        return
    fi
    i=1
    while [ "$i" -le "$blocks" ]; do
        check_block "$1" "$2" "$i"
        i=$((i + 1))
    done
    check_coverage "${1##*/}" "$2"
}

# ---------------------------------------------------------------- main

case ${1:-} in
    --dump)
        [ $# -ge 6 ] || usage
        case $6 in ppc) march=powerpc ;; m68k) march=m68k:68020 ;; *) usage ;; esac
        if tool_missing "$6"; then skip; fi
        : > "$T/nolet"
        a_name=$2 a_func=$3 a_file=$4 a_base=$5 a_cpu=$6
        shift 6
        for v in "$@"; do printf '%s\n' "#define ${v%%=*} ${v#*=}" >> "$T/nolet"; done
        set -- --dump "$a_name" "$a_func" "$a_file" "$a_base" "$a_cpu"
        get_bytes "$2" "$3" "$4" "$T/nolet" || { printf '%s\n' "FAIL $2: $WHY" >&2; exit 1; }
        if [ "$6" = ppc ]; then p=$PPC; else p=$M68K; fi
        printf '%s\n' "# ARRAY $2 IN $3 FILE $4 BASE $5 CPU $6   ($(($(wc -l < "$BYTES"))) bytes)"
        "${p}objdump" -D -z -b binary -m "$march" -EB --adjust-vma="$5" "$BYTES.bin" | sed '1,/^0*[0-9a-f]* </d'
        exit 0
        ;;
    --file)
        [ $# -eq 2 ] || usage
        [ -f "$2" ] || { printf '%s\n' "FAIL no such file: $2"; exit 1; }
        set -- "$2"
        ;;
    "")
        set -- "$HERE"/*.S
        [ -f "$1" ] || { printf '%s\n' "FAIL no .S files in $HERE"; exit 1; }
        ;;
    *) usage ;;
esac

for f in "$@"; do
    for c in $(awk '/^#[ \t]*(ARRAY|BUILT|TABLE)[ \t]/ { for (i = 2; i < NF; i++) if ($i == "CPU") print $(i + 1) }' "$f" | sort -u); do
        if tool_missing "$c"; then skip; fi
    done
done
command -v "$CC" > /dev/null 2>&1 || { printf '%s\n' "FAIL no host C compiler ($CC)"; exit 1; }

j=0
for f in "$@"; do
    j=$((j + 1))
    split_file "$f" "$T/f$j"
done
prefetch
j=0
for f in "$@"; do
    j=$((j + 1))
    check_file "$f" "$T/f$j"
done
printf '%s\n' "patch_source: $n_ok ok, $n_fail failed, $# file(s)"
[ "$n_fail" -eq 0 ]
