#!/bin/sh
# check_msvc_casts.sh DIR... -- the Linux stand-in for one MSVC error: C4310 (/W4 /WX), a cast of a constant
# above 0x7F to char, as in (char)0xC9. GCC and Clang say nothing; write '\xC9' instead. It sees literal
# constants only, not named ones. --self-test checks the check itself.
value='(0[xX]0*([89a-fA-F][0-9a-fA-F]|[1-9a-fA-F][0-9a-fA-F]{2,})|12[89]|1[3-9][0-9]|[2-9][0-9]{2}|[1-9][0-9]{3,})'
cast="\\([ ]*(signed +)?(char|int8_t)[ ]*\\)[ ]*(\\([ ]*$value[uUlL]*[ ]*\\)|$value[uUlL]*([^0-9a-zA-Z_]|\$))"

if [ "$1" = --self-test ]; then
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
echo "MSVC constant-cast check PASS."
