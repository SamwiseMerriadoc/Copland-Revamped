#!/bin/sh
# Test of tools/scripts/emu_slot.sh. Needs no emulator. The slot logic is tested with a fake systemd-run
# (it drops the systemd options and runs the command), so it runs on any Linux host with flock; the real
# systemd-run --user --scope part is skipped LOUDLY when the host cannot create a user scope.
# Scratch files go to build/emu_slot_test.<pid> under the repository (never /tmp, which is RAM).
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
TOOL=$ROOT/tools/scripts/emu_slot.sh
T=$ROOT/build/emu_slot_test.$$
PIDS=
FAILS=0
PASSES=0

mkdir -p "$T" || exit 1
cleanup() {
    for p in $PIDS; do kill -9 "$p" 2>/dev/null; done
    rm -rf "$T"
}
trap cleanup EXIT INT TERM

pass() { PASSES=$((PASSES + 1)); echo "ok   $1"; }
fail() { FAILS=$((FAILS + 1)); echo "FAIL $1${2:+ ($2)}"; }
check() { # check NAME EXPECTED ACTUAL
    if [ "$2" = "$3" ]; then pass "$1"; else fail "$1" "expected '$2', got '$3'"; fi
}
wait_for() { # wait_for FILE SECONDS: wait until FILE is non-empty
    i=0
    while [ ! -s "$1" ] && [ "$i" -lt $(($2 * 10)) ]; do sleep 0.1; i=$((i + 1)); done
    [ -s "$1" ]
}

command -v flock >/dev/null 2>&1 || { echo "SKIP: flock not installed (whole test)"; exit 0; }
sh -n "$TOOL" || { echo "FAIL sh -n"; exit 1; }
pass "sh -n emu_slot.sh"

# Fake systemd-run: skips its options up to "--", then runs the command in place.
cat >"$T/fake-systemd-run" <<'EOF'
#!/bin/sh
while [ $# -gt 0 ] && [ "$1" != "--" ]; do shift; done
shift
exec "$@"
EOF
chmod +x "$T/fake-systemd-run"
meminfo() { # meminfo AVAILABLE_MB SWAPFREE_MB
    printf 'MemTotal: 99999999 kB\nMemAvailable: %s kB\nSwapFree: %s kB\n' $(($1 * 1024)) $(($2 * 1024)) >"$T/meminfo"
}
meminfo 100000 100000
export EMU_SLOT_DIR=$T/slots EMU_SLOT_SYSTEMD_RUN=$T/fake-systemd-run EMU_SLOT_MEMINFO=$T/meminfo
export EMU_SLOT_RESERVE_MB=0 EMU_SLOT_MIN_SWAP_MB=0
HOLD='echo "$COPLAND_EMU_SLOT $COPLAND_EMU_DISPLAY" >"$1"; exec sleep 60'

# 1. usage
sh "$TOOL" >/dev/null 2>&1; check "no command is a usage error" 2 $?
sh "$TOOL" --slots 0 -- true >/dev/null 2>&1; check "--slots 0 is a usage error" 2 $?
sh "$TOOL" --bogus -- true >/dev/null 2>&1; check "unknown option is a usage error" 2 $?
sh "$TOOL" --mem-mb 12 -- true >/dev/null 2>&1; check "--mem-mb 12 is a usage error" 2 $?

# 2. the command's status passes through, slot and display are exported
out=$(sh "$TOOL" -- sh -c 'echo "$COPLAND_EMU_SLOT $COPLAND_EMU_DISPLAY"; exit 7' 2>/dev/null)
rc=$?
check "command exit status passes through" 7 "$rc"
check "free tool takes slot 1 / :51" "1 :51" "$out"

# 3. four concurrent holders, three slots
n=1
while [ "$n" -le 4 ]; do
    sh "$TOOL" -- sh -c "$HOLD" sh "$T/h$n" >/dev/null 2>"$T/h$n.err" &
    eval "P$n=\$!"
    PIDS="$PIDS $!"
    n=$((n + 1))
done
sleep 3
alive=0
dead=0
deadrc=
for n in 1 2 3 4; do
    eval "p=\$P$n"
    if kill -0 "$p" 2>/dev/null; then
        alive=$((alive + 1))
    else
        dead=$((dead + 1))
        wait "$p"
        deadrc=$?
    fi
done
check "four concurrent holders: three keep running" 3 "$alive"
check "four concurrent holders: one gives up" 1 "$dead"
check "the one that gave up says no free slot (exit 3)" 3 "$deadrc"
slots=$(cat "$T"/h1 "$T"/h2 "$T"/h3 "$T"/h4 2>/dev/null | sort | tr '\n' ',')
check "the three get different slots and displays" "1 :51,2 :52,3 :53," "$slots"
sh "$TOOL" --status >"$T/status.txt" 2>&1
check "--status shows three held slots" 3 "$(grep -c HELD "$T/status.txt")"

# 4. a killed holder frees its slot (the lock goes with the process)
for n in 1 2 3 4; do
    eval "p=\$P$n"
    kill -0 "$p" 2>/dev/null && [ "$(cut -d' ' -f1 "$T/h$n" 2>/dev/null)" = 2 ] && VICTIM=$p
done
kill -9 "$VICTIM"
sleep 0.5
got=$(sh "$TOOL" -- sh -c 'echo $COPLAND_EMU_SLOT' 2>/dev/null)
check "after kill -9 of the slot-2 holder the next run gets slot 2" 2 "$got"

# 5. --wait picks up a slot when one frees
sh "$TOOL" -- sh -c "$HOLD" sh "$T/h5" >/dev/null 2>&1 &     # takes the freed slot 2 again: all three held
PIDS="$PIDS $!"
wait_for "$T/h5" 5 || fail "wait: filler holder did not start"
sh "$TOOL" --status 2>&1 | grep -c HELD >"$T/held.n"
check "all three slots held before the waiter starts" 3 "$(cat "$T/held.n")"
sh "$TOOL" --wait 20 -- sh -c 'echo $COPLAND_EMU_SLOT' >"$T/w.out" 2>/dev/null &
WP=$!
PIDS="$PIDS $WP"
sleep 2
kill -0 "$WP" 2>/dev/null && pass "--wait: waiter is still waiting while no slot is free" || fail "--wait: waiter gave up early"
for n in 1 2 3 4; do
    eval "p=\$P$n"
    if [ "$(cut -d' ' -f1 "$T/h$n" 2>/dev/null)" = 3 ] && kill -0 "$p" 2>/dev/null; then kill -9 "$p"; break; fi
done
wait "$WP"
wrc=$?
check "--wait: waiter ran after a slot freed (exit 0)" 0 "$wrc"
check "--wait: waiter got the freed slot 3" 3 "$(cat "$T/w.out")"
for p in $PIDS; do kill -9 "$p" 2>/dev/null; done
PIDS=
sleep 0.5

# 6. memory gate
sh "$TOOL" --mem-mb 99999999 -- true >/dev/null 2>&1; check "impossible --mem-mb is refused with exit 4" 4 $?
meminfo 100000 10
EMU_SLOT_MIN_SWAP_MB=1024 sh "$TOOL" -- true >/dev/null 2>&1; check "too little free swap is refused with exit 4" 4 $?
# accounting of running emulators: avail 3600, cap 1000, reserve 1536. First needs 2536, the second 3536 (the
# first may still grow by its whole cap), the third 4536 > 3600.
meminfo 3600 100000
export EMU_SLOT_RESERVE_MB=1536
sh "$TOOL" --mem-mb 1000 -- sh -c "$HOLD" sh "$T/g1" >/dev/null 2>&1 &
PIDS="$PIDS $!"
wait_for "$T/g1" 5 || fail "gate: first holder did not start"
sh "$TOOL" --mem-mb 1000 -- sh -c "$HOLD" sh "$T/g2" >/dev/null 2>&1 &
PIDS="$PIDS $!"
wait_for "$T/g2" 5 || fail "gate: second holder did not start"
sh "$TOOL" --mem-mb 1000 -- true >/dev/null 2>&1
check "gate counts what running emulators may still grow: third is refused (exit 4)" 4 $?
for p in $PIDS; do kill -9 "$p" 2>/dev/null; done
PIDS=
export EMU_SLOT_RESERVE_MB=0

# 7. systemd-run missing is refused, never run uncapped
EMU_SLOT_SYSTEMD_RUN=/nonexistent/systemd-run sh "$TOOL" -- touch "$T/uncapped" >/dev/null 2>&1
check "missing systemd-run is refused with exit 5" 5 $?
[ -e "$T/uncapped" ] && fail "command ran uncapped" || pass "command was not run uncapped"

# 8. the real systemd-run --user --scope, when the host can do it
unset EMU_SLOT_SYSTEMD_RUN EMU_SLOT_MEMINFO
if command -v systemd-run >/dev/null 2>&1 && systemd-run --user --scope -q -- true >/dev/null 2>&1; then
    export EMU_SLOT_UNIT_PREFIX=copland-emu-test$$-
    got=$(sh "$TOOL" --mem-mb 512 -- sh -c 'cg=$(sed "s/^0:://" /proc/self/cgroup); echo "$(cat /sys/fs/cgroup$cg/memory.max) $(cat /sys/fs/cgroup$cg/memory.swap.max) $COPLAND_EMU_DISPLAY"' 2>/dev/null)
    check "real systemd-run scope: MemoryMax 512 MB, no swap, display :51" "536870912 0 :51" "$got"
else
    echo "SKIP: systemd-run --user --scope is not usable on this host; the real MemoryMax scope was NOT tested"
fi

echo "emu_slot test: $PASSES passed, $FAILS failed"
[ "$FAILS" -eq 0 ]
