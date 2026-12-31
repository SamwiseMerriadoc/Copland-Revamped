#!/bin/sh
# check_input_lines.sh ROOT -- the key-timing counters ("INPUT events=", "INPUTSTAT") are formatted ONLY inside #ifdef OTMOD_DEBUG_LINES (round 35d: key timing says something about what a person types;
# the shipped module must not even contain the text). Also: no other source under source/copland/net/otmod prints "INPUTSTAT"/"entropy: groups" outside such a block.
set -eu
root=${1:-.}
fail=0
for f in "$root"/source/copland/net/otmod/*.c; do
    awk -v F="$f" '
        /^#[ \t]*if/ { depth++; if ($0 ~ /OTMOD_DEBUG_LINES/ && $0 !~ /ifndef/) dbg[depth]=1; else dbg[depth]=0 }
        /^#[ \t]*endif/ { dbg[depth]=0; depth-- }
        /"[^"]*(INPUTSTAT|INPUT events=|INPUTEV|DISKEV|ENTSTATE|entropy: groups)/ {
            on=0; for (i=1;i<=depth;i++) if (dbg[i]) on=1
            if (!on) { printf "FAIL %s:%d key-timing line outside OTMOD_DEBUG_LINES: %s\n", F, NR, $0; bad=1 }
        }
        END { exit bad }' "$f" || fail=1
done
[ $fail -eq 0 ] && echo "PASS  key-timing lines exist only inside OTMOD_DEBUG_LINES blocks" || exit 1
