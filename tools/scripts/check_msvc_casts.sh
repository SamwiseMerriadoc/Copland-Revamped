#!/bin/sh
# check_msvc_casts.sh DIR... -- the Linux stand-in for one MSVC error: C4310 (/W4 /WX), a cast of a constant
# above 0x7F to char, as in (char)0xC9. GCC and Clang say nothing; write '\xC9' instead. It sees literal
# constants only, not named ones. --self-test checks the check itself.
# Also C4005: an unguarded "#define _CRT_SECURE_NO_WARNINGS" in a file that CMake already compiles with
# that macro (everything in tools/host, and a test it links to coplandhost or iso_suite_host). Run from the
# repository root.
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

if [ "$1" = --self-test ]; then
    tmp=$(mktemp -d) || exit 2
    mkdir -p "$tmp/tools/host" "$tmp/tests/unit"
    echo '#define _CRT_SECURE_NO_WARNINGS' > "$tmp/tools/host/bare.c"
    printf '#ifndef _CRT_SECURE_NO_WARNINGS\n#define _CRT_SECURE_NO_WARNINGS\n#endif\n' > "$tmp/tools/host/guarded.c"
    echo '#define _CRT_SECURE_NO_WARNINGS' > "$tmp/tests/unit/test_linked.c"
    echo '#define _CRT_SECURE_NO_WARNINGS' > "$tmp/tests/unit/test_alone.c"
    echo 'target_link_libraries(test_linked PRIVATE coplandhost)' > "$tmp/CMakeLists.txt"
    got=$(cd "$tmp" && redefinitions tools/host tests/unit | sort | tr '\n' ' ')
    rm -rf "$tmp"
    [ "$got" = "tests/unit/test_linked.c tools/host/bare.c " ] ||
        { echo "check_msvc_casts: self-test, redefinitions found: $got"; exit 1; }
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
echo "MSVC constant-cast and macro redefinition check PASS."
