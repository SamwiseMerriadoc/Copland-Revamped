#!/bin/sh
# check_msvc_casts.sh DIR... -- the Linux stand-in for one MSVC error: C4310 (/W4 /WX), a cast of a constant
# above 0x7F to char, as in (char)0xC9. GCC and Clang say nothing; write '\xC9' instead. It sees literal
# constants only, not named ones. --self-test checks the check itself.
# Also C4005: an unguarded "#define _CRT_SECURE_NO_WARNINGS" in a file that CMake already compiles with
# that macro (everything in tools/host, and a test it links to coplandhost or iso_suite_host).
# Also C4389: "n != (a != b)" or "(a < b) == n", a comparison or && || result (an int) against a name the file
# last declared unsigned (int, long), uint32_t, uint64_t, uintptr_t or size_t; write "(a != b ? 1u : 0u)". It sees
# one line at a time and no other int operands. Run from the repository root.
# Also C4702: "return value;" as the next statement of the block after ch_die(...), which never returns. It sees
# that one shape only. tools/host/copland_play is left out (not built on Windows).
# Also C4244: ch_buf_u8(buf, cond ? a : b) where an arm is a name or an expression (an int, not a constant) and the
# argument is not cast to (uint8_t); write ch_buf_u8(buf, (uint8_t)(cond ? a : b)). Ternaries of constants are left alone.
value='(0[xX]0*([89a-fA-F][0-9a-fA-F]|[1-9a-fA-F][0-9a-fA-F]{2,})|12[89]|1[3-9][0-9]|[2-9][0-9]{2}|[1-9][0-9]{3,})'
cast="\\([ ]*(signed +)?(char|int8_t)[ ]*\\)[ ]*(\\([ ]*$value[uUlL]*[ ]*\\)|$value[uUlL]*([^0-9a-zA-Z_]|\$))"

# Prints the files of DIR... that redefine the macro; status 1 if there are any.
redefinitions() {
    bad=0
    for f in $(grep -rlE --include='*.c' --include='*.h' '^[ ]*#[ ]*define[ ]+_CRT_SECURE_NO_WARNINGS' "$@"); do
        awk '/^[ ]*#[ ]*define[ ]+_CRT_SECURE_NO_WARNINGS/ && prev !~ /^[ ]*#[ ]*ifndef[ ]+_CRT_SECURE_NO_WARNINGS/ \
             { found = 1 } { prev = $0 } END { exit !found }' "$f" || continue
        case $f in
        tools/host/*) ;;
        *)
            name=$(basename "$f" .c)
            grep -qsE "target_(link_libraries|compile_definitions)\($name .*(coplandhost|iso_suite_host|_CRT_SECURE)" \
                CMakeLists.txt tools/host/CMakeLists.txt || continue
            ;;
        esac
        echo "$f"
        bad=1
    done
    return $bad
}

# Prints "file:line: text" for each C4389 case in DIR...; status 1 if there are any.
mismatches() {
    bad=0
    for f in $(grep -rlE --include='*.c' --include='*.h' '[=!]=' "$@"); do
        awk '
        function clean(s) {
            gsub(/\047(\\.|[^\047\\])*\047/, "0", s); gsub(/"(\\.|[^"\\])*"/, "0", s)
            gsub(/\/\*([^*]|\*+[^*\/])*\*+\//, " ", s); sub(/\/[\/*].*/, "", s)
            gsub(/unsigned +(char|short)/, "char", s); return s # these two promote to int
        }
        # s: what one pair of parentheses holds. True if its value is a comparison or && || result.
        function boolean(s,    i, c, d, top) {
            for (i = 1; i <= length(s); i++) {
                c = substr(s, i, 1)
                if (c == "(" || c == "[") d++
                else if (c == ")" || c == "]") d--
                else if (!d) top = top c
            }
            gsub(/->|<<=?|>>=?/, " ", top)
            return top !~ /[?,]/ && top ~ /==|!=|<|>|&&|\|\|/
        }
        # Position of the parenthesis that matches the one at p, searching in direction dir; 0 if not on this line.
        function match_paren(s, p, dir,    c, d) {
            for (; p >= 1 && p <= length(s); p += dir) {
                c = substr(s, p, 1)
                if (c == "(") d++; else if (c == ")") d--
                if (!d) return p
            }
            return 0
        }
        function last_name(s) { sub(/(\[[^][]*\])+$/, "", s); sub(/.*(\.|->)/, "", s); return s }
        BEGIN {
            type = "(^|[^A-Za-z0-9_])(unsigned([ ]+long)*([ ]+int)?|uint32_t|uint64_t|uintptr_t|size_t" \
                   "|char|short|int|long|bool|u?int8_t|u?int16_t|int32_t|int64_t|ssize_t)[ ]+"
            name = "[A-Za-z_][A-Za-z0-9_]*"
            chain = name "((\\.|->)" name "|\\[[^][]*\\])*"
        }
        { # each name as last declared, also "unsigned i, n = 0;"
            s = clean($0)
            while (match(s, type)) {
                u = substr(s, RSTART, RLENGTH) ~ /unsigned|uint32_t|uint64_t|uintptr_t|size_t/ &&
                    substr(s, RSTART, RLENGTH) !~ /ssize_t/
                s = substr(s, RSTART + RLENGTH)
                while (match(s, "^" name)) {
                    n = substr(s, 1, RLENGTH); s = substr(s, RLENGTH + 1)
                    if (n !~ /^(char|short|long|int|unsigned)$/) unsig[n] = u
                    sub(/^[ ]*(\[[^][]*\])*[ ]*(=[^,;(){}]*)?/, "", s)
                    if (!sub(/^,[ ]*/, "", s)) break
                }
            }
        }
        {
            s = clean($0); from = 1; hit = 0
            while (match(substr(s, from), /[=!]=/)) {
                at = from + RSTART - 1; from = at + 2
                left = substr(s, 1, at - 1); right = substr(s, at + 2)
                sub(/[ ]+$/, "", left); sub(/^[ ]+/, "", right)
                if (substr(right, 1, 1) == "(") { # name != (a op b)
                    e = match_paren(right, 1, 1)
                    if (e && match(left, chain "$") && unsig[last_name(substr(left, RSTART))] &&
                        substr(left, 1, RSTART - 1) !~ /\([ ]*(signed|int)[ ]*\)[ ]*$/ &&
                        boolean(substr(right, 2, e - 2))) hit = 1
                }
                if (substr(left, length(left)) == ")") { # (a op b) != name
                    b = match_paren(left, length(left), -1)
                    if (b && substr(left, 1, b - 1) !~ /[A-Za-z0-9_][ ]*$|\)$/ && match(right, "^" chain)) {
                        n = substr(right, 1, RLENGTH)
                        if (substr(right, RLENGTH + 1) !~ /^[ ]*\(/ && unsig[last_name(n)] &&
                            boolean(substr(left, b + 1, length(left) - b - 1))) hit = 1
                    }
                }
            }
            if (hit) { print FILENAME ":" FNR ": " $0; found = 1 }
        }
        END { exit found }' "$f" || bad=1
    done
    return $bad
}

# Prints "file:line: text" for each C4702 case in DIR...; status 1 if there are any.
dead_returns() {
    bad=0
    for f in $(grep -rlE --include='*.c' --include='*.h' 'ch_die[ ]*\(' "$@"); do
        case $f in tools/host/copland_play/*) continue ;; esac
        awk '
        { s = $0; sub(/^[ \t]+/, "", s); ind = length($0) - length(s) }
        done && s != "" && s !~ /^(\/\/|\/\*|\*|#)/ {
            if (ind == want && s ~ /^return[ (]+[^ ;)]/) { print FILENAME ":" FNR ": " $0; found = 1 }
            done = 0
        }
        !call && s ~ /^ch_die[ ]*\(/ { call = 1; want = ind }
        call && s ~ /\)[ ]*;[ \t]*(\/\*.*\*\/[ \t]*)?$/ { call = 0; done = 1 }
        END { exit found }' "$f" || bad=1
    done
    return $bad
}

# Prints "file:line: text" for each C4244 case in DIR...; status 1 if there are any.
narrow_ternaries() {
    found=$(grep -rnE --include='*.c' --include='*.h' 'ch_buf_u8[ ]*\([^;]*\?[^;]*:[ ]*[A-Za-z_(]' "$@" | grep -vE 'ch_buf_u8[ ]*\([^,]*,[ ]*\(uint8_t\)') || return 0
    printf '%s\n' "$found"
    return 1
}

if [ "$1" = --self-test ]; then
    tmp=$(mktemp -d) || exit 2
    mkdir -p "$tmp/tools/host" "$tmp/tests/unit"
    echo '#define _CRT_SECURE_NO_WARNINGS' > "$tmp/tools/host/bare.c"
    printf '#ifndef _CRT_SECURE_NO_WARNINGS\n#define _CRT_SECURE_NO_WARNINGS\n#endif\n' > "$tmp/tools/host/guarded.c"
    echo '#define _CRT_SECURE_NO_WARNINGS' > "$tmp/tests/unit/test_linked.c"
    echo '#define _CRT_SECURE_NO_WARNINGS' > "$tmp/tests/unit/test_alone.c"
    echo 'target_link_libraries(test_linked PRIVATE coplandhost)' > "$tmp/CMakeLists.txt"
    got=$(cd "$tmp" && redefinitions tools/host tests/unit | sort | tr '\n' ' ')
    printf '%s\n' 'unsigned i, killed = 0;' 'uint32_t n; size_t len; int k; uint8_t c;' \
        'if (!w.moved || killed != (v != 0)) {' 'x = (a < b) == n;' 'x = s->len != (p && q);' \
        'x = n == ((a) >= 2);' > "$tmp/tests/unit/bad.c"
    printf '%s\n' 'unsigned killed; uint32_t n; int k; uint8_t c;' 'x = killed != (v != 0 ? 1u : 0u);' \
        'x = k != (v != 0);' 'x = c == (a < b);' 'x = n == (m << 2);' 'x = n != (uint32_t)(a == b);' \
        'x = f(a < b) == n;' 'x = (p->q) == n;' 'x = killed != (p->v);' '/* killed != (a == b) */' \
        'int ok; unsigned ok2;' 'x = (end == 1u) != ok;' 'unsigned v;' 'int v = 1; x = v != (a < b);' \
        > "$tmp/tests/unit/good.c"
    lines=$(cd "$tmp" && mismatches tests/unit | cut -d: -f1,2 | tr '\n' ' ')
    printf '%s\n' 'f() {' '    ch_die("a %d",' '           1);' '    /* c */' '    return NULL;' '}' \
        'g() {' '    if (x)' '        ch_die("b");' '    return 1;' '}' 'h() {' '    ch_die("c");' '    return;' '}' \
        > "$tmp/tests/unit/dead.c"
    dead=$(cd "$tmp" && dead_returns tests/unit | cut -d: -f1,2 | tr '\n' ' ')
    printf '%s\n' "ch_buf_u8(out, a == 1 ? 'x' : raw.p[i]);" "ch_buf_u8(&b, a ? b : (c));" > "$tmp/tests/unit/narrow_bad.c"
    printf '%s\n' "ch_buf_u8(out, (uint8_t)(a == 1 ? 'x' : raw.p[i]));" "ch_buf_u8(z, o->bad ? 0x02 : 0x01);" \
        "ch_buf_u8(&b, (uint8_t)x);" > "$tmp/tests/unit/narrow_good.c"
    narrow=$(cd "$tmp" && narrow_ternaries tests/unit | cut -d: -f1,2 | tr '\n' ' ')
    rm -rf "$tmp"
    [ "$narrow" = "tests/unit/narrow_bad.c:1 tests/unit/narrow_bad.c:2 " ] ||
        { echo "check_msvc_casts: self-test, narrowing ternaries found: $narrow"; exit 1; }
    [ "$dead" = "tests/unit/dead.c:5 " ] ||
        { echo "check_msvc_casts: self-test, dead returns found: $dead"; exit 1; }
    [ "$got" = "tests/unit/test_linked.c tools/host/bare.c " ] ||
        { echo "check_msvc_casts: self-test, redefinitions found: $got"; exit 1; }
    [ "$lines" = "tests/unit/bad.c:3 tests/unit/bad.c:4 tests/unit/bad.c:5 tests/unit/bad.c:6 " ] ||
        { echo "check_msvc_casts: self-test, mismatches found: $lines"; exit 1; }
    for bad in 'c = (char)0xC9;' 'c = (char) 0xd1; /* x */' 'f((signed char)200);' 'c = (int8_t)(0x80u);' \
               'c = (char)255'; do
        printf '%s\n' "$bad" | grep -Eq "$cast" || { echo "check_msvc_casts: self-test missed: $bad"; exit 1; }
    done
    for good in "c = '\\xC9';" 'c = (char)0x7F;' 'c = (char)127;' 'c = (unsigned char)0xC9;' \
                'c = (uint8_t)200;' 'c = (char)name[200];' 'c = (char)0x0A;'; do
        if printf '%s\n' "$good" | grep -Eq "$cast"; then
            echo "check_msvc_casts: self-test flagged: $good"; exit 1
        fi
    done
    exit 0
fi

[ $# -gt 0 ] || { echo "usage: check_msvc_casts.sh DIR... | --self-test"; exit 2; }
found=$(grep -rnE --include='*.c' --include='*.h' "$cast" "$@")
status=$?
if [ $status -eq 0 ]; then
    printf '%s\n' "$found"
    echo "check_msvc_casts: MSVC C4310; use a character literal such as '\\xC9'."
    exit 1
fi
[ $status -eq 1 ] || exit 2
if ! found=$(redefinitions "$@"); then
    printf '%s\n' "$found"
    echo "check_msvc_casts: MSVC C4005; CMake already defines _CRT_SECURE_NO_WARNINGS for these: drop the #define."
    exit 1
fi
if ! found=$(mismatches "$@"); then
    printf '%s\n' "$found"
    echo "check_msvc_casts: MSVC C4389; write the int side as (a != b ? 1u : 0u)."
    exit 1
fi
if ! found=$(dead_returns "$@"); then
    printf '%s\n' "$found"
    echo "check_msvc_casts: MSVC C4702; ch_die never returns: drop the return."
    exit 1
fi
if ! found=$(narrow_ternaries "$@"); then
    printf '%s\n' "$found"
    echo "check_msvc_casts: MSVC C4244; cast the ternary: ch_buf_u8(buf, (uint8_t)(c ? a : b))."
    exit 1
fi
echo "MSVC constant-cast, macro redefinition, signed/unsigned and dead-return check PASS."
