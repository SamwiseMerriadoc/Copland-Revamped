#!/bin/sh
# check_docs.sh <mdlinkcheck binary> — the `make docs` gate (POSIX sh, ADR-0009).
# 1. Self-test: the fixtures in tests/fixtures/mdlinkcheck/ must give 0 broken links (good.md) and
#    exactly 4 (bad.md), so a checker that stopped finding problems fails here.
# 2. The Discord docs watch list (ADR-0011: moving a watched file silently stops its posts): the
#    workflow's paths and the posting script's allowlist must be the same list, every path must
#    exist, and the watched development log must be the newest month's file.
# 3. The Discord screenshot list (screenshots/discord_picks.csv): every row must pass the posting
#    script's --check, so a bad row is found before the push that would post it.
# 4. Check every Markdown file in the repository (tracked, plus new files not ignored by git).
set -u
B=$1
F=tests/fixtures/mdlinkcheck
if ! "$B" "$F/good.md" "$F/other.md" >/dev/null; then
    echo "mdlinkcheck self-test FAILED: $F/good.md should have no broken links:"
    "$B" "$F/good.md" "$F/other.md"
    exit 1
fi
n=$("$B" "$F/bad.md" | grep -c "^$F/bad.md:[0-9]*: broken")
if [ "$n" -ne 4 ]; then
    echo "mdlinkcheck self-test FAILED: expected 4 broken links in $F/bad.md, found $n"
    exit 1
fi
W=.github/workflows/discord-docs.yml
S=tools/scripts/discord_post_docs.sh
if [ -f "$W" ] && [ -f "$S" ]; then
    wl=$(sed -n '/^    paths:/,/^  workflow_dispatch:/s/^      - //p' "$W" | sort)
    sl=$(sed -n '/^ALLOWLIST="/,/"$/p' "$S" | sed 's/^ALLOWLIST="//; s/"$//' | sort)
    if [ -z "$wl" ] || [ "$wl" != "$sl" ]; then
        echo "Discord watch list FAILED: $W paths and the ALLOWLIST in $S differ:"
        d=$(mktemp -d)
        printf '%s\n' "$wl" > "$d/workflow"; printf '%s\n' "$sl" > "$d/script"
        diff "$d/workflow" "$d/script"; rm -rf "$d"
        exit 1
    fi
    for p in $wl; do
        [ -f "$p" ] || { echo "Discord watch list FAILED: $p (in $W and $S) does not exist"; exit 1; }
    done
    newest=
    for f in documentation/history/development-log/[0-9][0-9][0-9][0-9]-[0-9][0-9].md; do
        [ -f "$f" ] && newest=$f     # glob expansion is sorted, so the last match is the newest month
    done
    if [ -n "$newest" ] && ! printf '%s\n' "$wl" | grep -qx "$newest"; then
        echo "Discord watch list FAILED: the newest development log is $newest; put it in $W and $S"
        echo "in place of the previous month's file, or the dev log stops posting."
        exit 1
    fi
    echo "Discord watch list: $(printf '%s\n' "$wl" | wc -l | tr -d ' ') paths, all present; dev log = ${newest:-none}."
fi
P=tools/scripts/discord_post_screenshots.sh
if [ -f "$P" ]; then
    sh "$P" --check || { echo "Discord screenshot list FAILED (see above)"; exit 1; }
fi
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    files=$(git ls-files --cached --others --exclude-standard '*.md' | grep -v "^$F/")
else
    files=$(find . -name '*.md' -not -path './build/*' -not -path './third_party/*' -not -path "./$F/*" | sed 's#^\./##')
fi
# shellcheck disable=SC2086  # file names contain no spaces (checked when this gate was added)
"$B" $files
