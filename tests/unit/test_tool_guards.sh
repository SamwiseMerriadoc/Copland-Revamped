#!/bin/sh
# test_tool_guards.sh SOURCE_DIR — CTest: a test script that needs several tools asks for every one of
# them. "command -v a b c" succeeds when any one exists, and a case then fails instead of being skipped.
set -eu
src=$1
fail() { echo "FAIL tool_guards: $*" >&2; exit 1; }
for f in "$src"/tests/unit/*.sh; do
    case $f in */test_tool_guards.sh) continue ;; esac
    if grep -nE '^[^#]*command -v +[A-Za-z0-9_-]+ +[A-Za-z0-9_-]' "$f"; then
        fail "${f##*/} asks 'command -v' about several tools at once"
    fi
done
for n in test_cstd.sh test_cmprun.sh test_cmpref.sh; do
    (
        eval "$(grep '^have() ' "$src/tests/unit/$n")"
        have sh true || fail "$n: two tools that exist"
        ! have sh no-such-tool-x || fail "$n: the second tool is missing"
        ! have no-such-tool-x sh || fail "$n: the first tool is missing"
    )
done
echo "tool_guards: all checks passed"
