#!/bin/sh
# Test of tools/scripts/discord_post_screenshots.sh and the approved list screenshots/discord_picks.csv.
# Builds a small throwaway git repository with made-up PNG files (a PNG signature plus text). Nothing
# leaves the host: the dry run calls nothing, and the live path runs against a fake curl and sleep.
# Scratch files go to build/discord_picks_test.<pid> under the repository. Exit 77 = skipped.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
TOOL=$ROOT/tools/scripts/discord_post_screenshots.sh
T=$ROOT/build/discord_picks_test.$$
FAILS=0
PASSES=0

for c in git jq; do
    command -v "$c" >/dev/null 2>&1 || { echo "SKIP: $c not installed (whole test)"; exit 77; }
done
mkdir -p "$T/repo/screenshots/d" "$T/bin" || exit 1
trap 'rm -rf "$T"' EXIT
trap 'exit 1' INT TERM

pass() { PASSES=$((PASSES + 1)); echo "ok   $1"; }
fail() { FAILS=$((FAILS + 1)); echo "FAIL $1${2:+ ($2)}"; }
check() { # check NAME EXPECTED ACTUAL
    if [ "$2" = "$3" ]; then pass "$1"; else fail "$1" "expected '$2', got '$3'"; fi
}
has() { # has NAME TEXT: the last output holds TEXT
    if grep -F -q -- "$2" "$T/out"; then pass "$1"; else fail "$1" "no '$2' in: $(cat "$T/out")"; fi
}
count() { grep -o -F -- "$1" "$T/out" | wc -l | tr -d ' '; }

sh -n "$TOOL" || { echo "FAIL sh -n"; exit 1; }
pass "sh -n discord_post_screenshots.sh"

export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test
unset DISCORD_SC_URL DRY_RUN MAX_POSTS
cd "$T/repo" || exit 1
git init -q . || exit 1

PICKS=screenshots/discord_picks.csv
INDEX=screenshots/index.csv
HEADER=run,file,kind,shows
echo 'date,run,machine,cpu,ram_mb,verdict,file,source,sha256' >"$INDEX"
image() { # image RUN MACHINE RAM NAME [first bytes, printf format]
    # shellcheck disable=SC2059  # the signature is a printf format on purpose
    printf "${5:-\\211PNG\\r\\n\\032\\n}" >"screenshots/d/$4"
    printf '%s' "$1 $4" >>"screenshots/d/$4"
    sum=$(sha256sum <"screenshots/d/$4" 2>/dev/null || shasum -a 256 <"screenshots/d/$4")
    echo "2026-12-22,$1,$2,601,$3,PASS,d/$4,src,${sum%% *}" >>"$INDEX"
}
image r1 pm7500 128 a.png
image r1 pm7500 128 a2.png
image r2 pmg3dt 128 b.png
image r3 pm7100 136 c.png
image r4 pmg3dt "" d.png
image r5 pm7500 128 e_seek_grab.png
image r6 pm7500 128 gone.png
image r7 pm7500 128 changed.png
image r8 pm7500 128 text.png 'plain text'
rm screenshots/d/gone.png
echo extra >>screenshots/d/changed.png
echo "$HEADER" >"$PICKS"
if ! { git add -A && git commit -q -m base; }; then echo "FAIL cannot commit"; exit 1; fi
BASE=$(git rev-parse HEAD)

commit_picks() { # commit_picks ROW...: the list = header + rows, on top of BASE
    git reset -q --hard "$BASE"
    printf '%s\n' "$HEADER" "$@" >"$PICKS"
    git commit -q --allow-empty -am picks
}
dry() { DRY_RUN=1 sh "$TOOL" "$@" >"$T/out" 2>&1; }
list_check() { sh "$TOOL" --check >"$T/out" 2>&1; }

# 1. header only
list_check; check "--check passes a header-only list" 0 $?
git commit -q --allow-empty -m empty
dry "$BASE" HEAD; check "push without new rows succeeds" 0 $?
has "push without new rows says so" "posting nothing"
check "push without new rows attaches nothing" 0 "$(count 'files[0]')"

# 2. one good row (the missing and altered images of other runs do not matter)
GOOD='r1,d/a.png,program,SimpleText 1.3 with a saved document'
commit_picks "$GOOD"
list_check; check "--check passes one good row" 0 $?
dry "$BASE" HEAD; check "dry run of one good row" 0 $?
has "caption line 1" '**SimpleText 1.3 with a saved document**'
has "caption line 2" 'Power Mac 7500 · 128 MB · run r1'
check "one files[0] for one row" 1 "$(count 'files[0]')"
check "never files[1]" 0 "$(count 'files[1]')"

# 3. three rows: one files[0] each; differing RAM numbers are allowed and logged
commit_picks "$GOOD" 'r3,d/c.png,machineinfo,About This Mac: Power Mac 7100/80 with 128 MB' \
    'r4,d/d.png,installer,An installer window'
dry "$BASE" HEAD; check "dry run of three rows" 0 $?
check "one files[0] per row" 3 "$(count "-F 'files[0]=")"
check "never files[1] with three rows" 0 "$(count 'files[1]')"
has "both RAM numbers logged" "ram_mb=136, 'shows' says 128 MB"
has "empty ram_mb leaves the amount out" 'Beige Power Mac G3 · run r4'
MAX_POSTS=1 dry "$BASE" HEAD; check "cap: succeeds" 0 $?
has "cap: says how many were left out" '2 row(s) left out'
check "cap: one attachment" 1 "$(count "-F 'files[0]=")"

# 4. bad rows: --check and the dry run fail, and the good row beside them is not posted
refuses() { # refuses NAME MESSAGE ROW...
    name=$1 msg=$2
    shift 2
    commit_picks 'r3,d/c.png,program,A good row' "$@"
    list_check; check "$name: --check fails" 1 $?
    has "$name: reason" "$msg"
    dry "$BASE" HEAD; check "$name: dry run fails" 1 $?
    check "$name: nothing planned" 0 "$(count 'files[0]')"
}
refuses "two rows for one run" "run r1 has 2 rows" "$GOOD" 'r1,d/a2.png,program,Again'
refuses "one file twice" "is named by 2 rows" "$GOOD" 'r2,d/a.png,program,Again'
refuses "unknown kind" "unknown kind 'desktop'" 'r1,d/a.png,desktop,A desktop'
refuses "three fields" "not four fields" 'r1,d/a.png,program'
refuses "comma in shows" "not four fields" 'r1,d/a.png,program,One, two'
refuses "quote in shows" "quote in 'shows'" 'r1,d/a.png,program,The "best" one'
refuses "empty shows" "empty 'shows'" 'r1,d/a.png,program,'
refuses "long shows" "121 characters" "r1,d/a.png,program,$(printf '%0121d' 0)"
refuses "run and file do not match" "no row in $INDEX" 'r2,d/a.png,program,Wrong run'
refuses "missing image" "image missing" 'r6,d/gone.png,program,Gone'
refuses "wrong hash" "SHA-256 of screenshots/d/changed.png differs" 'r7,d/changed.png,program,Changed'
refuses "not a PNG" "is not a PNG" 'r8,d/text.png,program,Text'
refuses "seek_grab file" "pointer-seek grab" 'r5,d/e_seek_grab.png,program,Grab'
refuses "machineinfo without RAM" "name the RAM" 'r1,d/a.png,machineinfo,Power Mac 7500'
refuses "machineinfo without machine" "name the machine" 'r1,d/a.png,machineinfo,About This Mac with 128 MB'
refuses "machineinfo naming another machine" "name the machine" \
    'r1,d/a.png,machineinfo,Power Mac 7100/80 with 128 MB'
refuses "machineinfo with empty ram_mb" "needs ram_mb" 'r4,d/d.png,machineinfo,Power Mac G3 with 128 MB'

printf 'run,file\n' >"$PICKS"
list_check; check "wrong header fails" 1 $?

# 5. an edited row of an already listed run is not posted again; odd ranges post nothing
commit_picks "$GOOD"
listed=$(git rev-parse HEAD)
printf '%s\n' "$HEADER" 'r1,d/a2.png,program,Another picture' >"$PICKS"
git commit -q -am swap
dry "$listed" HEAD; check "swapped picture: succeeds" 0 $?
check "swapped picture: not posted" 0 "$(count 'files[0]')"
dry 0000000000000000000000000000000000000000 HEAD; check "all-zeros BEFORE" 0 $?
has "all-zeros BEFORE posts nothing" "posting nothing"
dry HEAD "$BASE"; check "non-ancestor BEFORE" 0 $?
has "non-ancestor BEFORE posts nothing" "not an ancestor"

# 6. live path, with a fake curl (the first call answers 429) and a fake sleep
cat >"$T/bin/curl" <<'EOF2'
#!/bin/sh
echo call >>"$FAKE_DIR/calls"
while [ $# -gt 0 ]; do
    [ "$1" = -o ] && out=$2
    shift
done
if [ "$(wc -l <"$FAKE_DIR/calls")" -eq 1 ]; then
    echo '{"retry_after": 0.5}' >"$out"; printf 429; exit 22
fi
echo '{}' >"$out"; printf 200
EOF2
cat >"$T/bin/sleep" <<'EOF2'
#!/bin/sh
echo "$1" >>"$FAKE_DIR/sleeps"
EOF2
chmod +x "$T/bin/curl" "$T/bin/sleep"
live() {
    rm -f "$T/calls" "$T/sleeps"
    FAKE_DIR=$T PATH=$T/bin:$PATH sh "$TOOL" "$@" >"$T/out" 2>&1
}
called() { if [ -f "$T/calls" ]; then echo yes; else echo no; fi; }
commit_picks "$GOOD" 'r2,d/b.png,program,Another program'
live "$BASE" HEAD; check "live without the secret is refused" 1 $?
check "no call without the secret" no "$(called)"
export DISCORD_SC_URL=https://example.invalid/hook-token
live "$BASE" HEAD; check "live: two rows" 0 $?
check "live: two posts plus one retry" 3 "$(wc -l <"$T/calls" | tr -d ' ')"
check "live: waits retry_after, then 2 s between posts" "0.5 2" "$(tr '\n' ' ' <"$T/sleeps" | sed 's/ $//')"
check "live: URL never printed" 0 "$(count 'hook-token')"
commit_picks "$GOOD" 'r6,d/gone.png,program,Gone'
live "$BASE" HEAD; check "live: a bad row fails" 1 $?
check "live: a bad row posts nothing" no "$(called)"

echo "passed $PASSES, failed $FAILS"
[ "$FAILS" -eq 0 ]
