#!/bin/sh
# Test of tools/scripts/emu_slot.sh. Needs no emulator. The slot logic is tested with a fake systemd-run
# (it drops the systemd options and runs the command), so it runs on any Linux host with flock; the real
# systemd-run --user --scope part is skipped LOUDLY when the host cannot create a user scope.
# Scratch files go to build/emu_slot_test.<pid> under the repository (never /tmp, which is RAM).
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
TOOL=${EMU_SLOT_TEST_TOOL:-$ROOT/tools/scripts/emu_slot.sh}
T=$ROOT/build/emu_slot_test.$$
PIDS=
FAILS=0
PASSES=0

mkdir -p "$T" || exit 1
cleanup() {
    for p in $PIDS; do kill -9 "$p" 2>/dev/null; done
    [ ! -p "$T/xvfb.fifo" ] || echo end 1<>"$T/xvfb.fifo"    # ends the stand-in Xvfb of section 8 if left over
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
mkdir -p "$T/proc"     # fake /proc: never scan the real one (another session may run a real emulator)
export EMU_SLOT_PROC=$T/proc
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

# 3. four concurrent holders, three slots (--slots 3)
n=1
while [ "$n" -le 4 ]; do
    sh "$TOOL" --slots 3 -- sh -c "$HOLD" sh "$T/h$n" >/dev/null 2>"$T/h$n.err" &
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
got=$(sh "$TOOL" --slots 3 -- sh -c 'echo $COPLAND_EMU_SLOT' 2>/dev/null)
check "after kill -9 of the slot-2 holder the next run gets slot 2" 2 "$got"

# 5. --wait picks up a slot when one frees
sh "$TOOL" --slots 3 -- sh -c "$HOLD" sh "$T/h5" >/dev/null 2>&1 &     # takes the freed slot 2 again: all three held
PIDS="$PIDS $!"
wait_for "$T/h5" 5 || fail "wait: filler holder did not start"
sh "$TOOL" --status 2>&1 | grep -c HELD >"$T/held.n"
check "all three slots held before the waiter starts" 3 "$(cat "$T/held.n")"
sh "$TOOL" --slots 3 --wait 20 -- sh -c 'echo $COPLAND_EMU_SLOT' >"$T/w.out" 2>/dev/null &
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

# 5b. the default is eight slots, on :51 to :58; a ninth holder gets exit 3
n=1
while [ "$n" -le 8 ]; do
    sh "$TOOL" -- sh -c "$HOLD" sh "$T/d$n" >/dev/null 2>&1 &
    PIDS="$PIDS $!"
    wait_for "$T/d$n" 5 || fail "default: holder $n did not start"
    n=$((n + 1))
done
slots=$(cat "$T"/d[1-8] 2>/dev/null | sort | tr '\n' ',')
check "default: eight holders on :51 to :58" "1 :51,2 :52,3 :53,4 :54,5 :55,6 :56,7 :57,8 :58," "$slots"
sh "$TOOL" -- true >/dev/null 2>&1
check "default: the ninth holder gets exit 3" 3 $?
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

# 6b. unmanaged emulators (fake process tree, no real process)
fakeproc() { # fakeproc PID COMM CGROUPTEXT
    mkdir -p "$T/proc/$1"
    printf '%s\n' "$2" >"$T/proc/$1/comm"
    printf '%s\n' "$3" >"$T/proc/$1/cgroup"
}
meminfo 100000 100000
fakeproc 4242 dingusppc "0::/user.slice/user-1000.slice/session-3.scope"
HOLD1='exec sleep 60'
sh "$TOOL" -- sh -c "$HOLD1" >/dev/null 2>&1 &
PIDS="$PIDS $!"
sh "$TOOL" -- sh -c "$HOLD1" >/dev/null 2>&1 &
PIDS="$PIDS $!"
sleep 1
sh "$TOOL" --status >"$T/status2.txt" 2>&1
check "unmanaged: two slots held" 2 "$(grep -c HELD "$T/status2.txt")"
check "--status lists the unmanaged emulator" 1 "$(grep -c 'pid 4242  dingusppc' "$T/status2.txt")"
sh "$TOOL" --slots 3 -- true >"$T/u.out" 2>&1
check "unmanaged dingusppc + 2 held with --slots 3: third holder gets exit 3" 3 $?
grep -q 4242 "$T/u.out" && pass "the refusal names the unmanaged PID" || fail "refusal does not name PID 4242" "$(cat "$T/u.out")"
for p in $PIDS; do kill -9 "$p" 2>/dev/null; done
PIDS=
sleep 0.5
sh "$TOOL" -- true >/dev/null 2>&1
check "unmanaged dingusppc + 0 held: a holder is admitted" 0 $?
sh "$TOOL" --slots 1 -- true >/dev/null 2>&1
check "unmanaged dingusppc with --slots 1: refused (exit 3)" 3 $?

# managed (cgroup holds the unit prefix) is not counted; other names are not counted; qemu-system-* is
rm -rf "$T/proc"/*
fakeproc 4300 dingusppc "0::/user.slice/user-1000.slice/user@1000.service/app.slice/copland-emu-slot2.scope"
fakeproc 4301 bash "0::/user.slice/x.scope"
fakeproc 4302 dingusppc-tool "0::/user.slice/x.scope"
mkdir -p "$T/proc/self" "$T/proc/vanished"; echo dingusppc >"$T/proc/self/comm"   # non-numeric / half-built entries
sh "$TOOL" --slots 1 -- true >/dev/null 2>&1
check "managed dingusppc, other names and non-numeric entries are not counted" 0 $?
fakeproc 4303 qemu-system-m68k "0::/user.slice/x.scope"
fakeproc 4304 qemu-system-ppc "0::/user.slice/x.scope"
sh "$TOOL" --slots 2 -- true >"$T/u2.out" 2>&1
check "two qemu-system-* count: --slots 2 refused (exit 3)" 3 $?
grep -q 4303 "$T/u2.out" && grep -q 4304 "$T/u2.out" && pass "refusal names both qemu PIDs" || fail "refusal does not name 4303/4304" "$(cat "$T/u2.out")"
sh "$TOOL" --slots 3 -- true >/dev/null 2>&1
check "two qemu-system-* with --slots 3: one slot left, admitted" 0 $?

# memory: each unmanaged emulator adds a full cap. cap 1000, reserve 0, avail 1500: fine alone, 2000 needed with one
rm -rf "$T/proc"/*
meminfo 1500 100000
sh "$TOOL" --mem-mb 1000 -- true >/dev/null 2>&1
check "memory: 1500 MB available admits a 1000 MB cap with no unmanaged emulator" 0 $?
fakeproc 4400 dingusppc "0::/user.slice/x.scope"
sh "$TOOL" --mem-mb 1000 -- true >"$T/m.out" 2>&1
check "memory: the same request with one unmanaged emulator is refused (exit 4)" 4 $?
grep -q 'unmanaged' "$T/m.out" && pass "memory refusal mentions the unmanaged emulator" || fail "memory refusal silent about unmanaged" "$(cat "$T/m.out")"
meminfo 2000 100000
sh "$TOOL" --mem-mb 1000 -- true >/dev/null 2>&1
check "memory: 2000 MB available admits it again with one unmanaged emulator" 0 $?
rm -rf "$T/proc"/*
meminfo 100000 100000

# 6c. default slot directory (EMU_SLOT_DIR unset); always temporary directories, never the real runtime dir
mkdir -p "$T/xdg" "$T/tmpd"
chmod 700 "$T/xdg"
(unset EMU_SLOT_DIR; XDG_RUNTIME_DIR=$T/xdg TMPDIR=$T/tmpd sh "$TOOL" -- true >/dev/null 2>&1)
check "default dir with XDG_RUNTIME_DIR: run succeeds" 0 $?
[ -e "$T/xdg/copland-emu-slots/gate.lock" ] && pass "locks are in \$XDG_RUNTIME_DIR/copland-emu-slots" || fail "no gate.lock in XDG dir"
check "XDG slot directory has mode 700" 700 "$(stat -c %a "$T/xdg/copland-emu-slots" 2>/dev/null)"
uid=$(id -u)
(unset EMU_SLOT_DIR XDG_RUNTIME_DIR; TMPDIR=$T/tmpd sh "$TOOL" -- true >/dev/null 2>&1)
check "default dir without XDG_RUNTIME_DIR: run succeeds" 0 $?
[ -e "$T/tmpd/copland-emu-slots-$uid/gate.lock" ] && pass "locks are in \$TMPDIR/copland-emu-slots-<uid>" || fail "no gate.lock in TMPDIR dir"
check "fallback slot directory has mode 700" 700 "$(stat -c %a "$T/tmpd/copland-emu-slots-$uid" 2>/dev/null)"
# a symlinked fallback directory is refused (exit 6); a foreign-owned one needs another user and is not tested
mkdir -p "$T/tmpd2" "$T/elsewhere"
ln -s "$T/elsewhere" "$T/tmpd2/copland-emu-slots-$uid"
(unset EMU_SLOT_DIR XDG_RUNTIME_DIR; TMPDIR=$T/tmpd2 sh "$TOOL" -- true >/dev/null 2>&1)
check "symlinked fallback directory is refused (exit 6)" 6 $?

# 6d. the scope of an ended run is still loaded: lock free, unit name taken. Stub systemctl and a systemd-run
# that refuses a loaded unit name, as the real one does. A unit's state is the file units/<unit>: "LOAD ACTIVE";
# no file, or "not-found inactive", means gone.
cat >"$T/fake-systemctl" <<'EOF'
#!/bin/sh
U=${FAKE_UNITS:?}
[ "$1" = --user ] && shift
verb=$1
shift
case $verb in
show)
    first=1
    while [ $# -gt 0 ]; do
        case $1 in
        -p) shift 2; continue ;;
        esac
        load=not-found active=inactive
        [ -f "$U/$1" ] && read -r load active <"$U/$1"
        [ "$first" -eq 1 ] || echo
        first=0
        printf 'Id=%s\nLoadState=%s\nActiveState=%s\n' "$1" "$load" "$active"
        shift
    done
    ;;
reset-failed)
    echo "$*" >>"$U/reset.log"
    for u in "$@"; do
        [ -e "$U/stuck.$u" ] || echo 'not-found inactive' >"$U/$u"
    done
    ;;
esac
EOF
cat >"$T/fake-systemd-run-units" <<'EOF'
#!/bin/sh
unit=
while [ $# -gt 0 ] && [ "$1" != "--" ]; do
    case $1 in --unit=*) unit=${1#--unit=} ;; esac
    shift
done
shift
f=${FAKE_UNITS:?}/$unit.scope
if [ -n "$unit" ] && [ -f "$f" ] && ! grep -q '^not-found' "$f"; then
    echo "Failed to start transient scope unit: Unit $unit.scope was already loaded or has a fragment file." >&2
    exit 1
fi
exec "$@"
EOF
chmod +x "$T/fake-systemctl" "$T/fake-systemd-run-units"
mkdir -p "$T/units" "$T/proc_ending"
(
    export FAKE_UNITS=$T/units EMU_SLOT_SYSTEMCTL=$T/fake-systemctl EMU_SLOT_SYSTEMD_RUN=$T/fake-systemd-run-units
    export EMU_SLOT_DIR=$T/slots_ending EMU_SLOT_PROC=$T/proc_ending
    P=copland-emu-slot
    SAY='echo $COPLAND_EMU_SLOT'
    unit() { echo "$2 $3" >"$T/units/$P$1.scope"; }
    gone() { unit "$1" not-found inactive; }
    proc() { # proc PID CGROUPTEXT: a fake dingusppc
        mkdir -p "$T/proc_ending/$1"
        echo dingusppc >"$T/proc_ending/$1/comm"
        echo "$2" >"$T/proc_ending/$1/cgroup"
    }

    # (a) lock free + scope active: another slot is taken
    unit 1 loaded active
    got=$(sh "$TOOL" -- sh -c "$SAY" 2>/dev/null)
    check "ending scope: the next slot is taken" "0 2" "$? $got"
    unit 1 loaded deactivating
    got=$(sh "$TOOL" -- sh -c "$SAY" 2>/dev/null)
    check "deactivating scope: the next slot is taken" 2 "$got"
    unit 1 loaded inactive
    got=$(sh "$TOOL" -- sh -c "$SAY" 2>/dev/null)
    check "inactive but still loaded scope: the next slot is taken" 2 "$got"
    unit 1 loaded active
    sh "$TOOL" --status >"$T/st3.txt" 2>&1
    check "--status shows the ending slot as ENDING" 1 "$(grep -c '^slot 1 .*ENDING' "$T/st3.txt")"

    # counted once: as a held slot, not also as unmanaged
    proc 4500 "0::/user.slice/app.slice/${P}1.scope"
    sh "$TOOL" --slots 2 -- true >/dev/null 2>&1
    check "ending scope with its emulator counts once: --slots 2 admits one more" 0 $?
    proc 4501 "0::/user.slice/x.scope"
    sh "$TOOL" --slots 2 -- true >/dev/null 2>&1
    check "ending scope counts against --slots: with one unmanaged, --slots 2 is refused" 3 $?
    echo bash >"$T/proc_ending/4500/comm"
    echo bash >"$T/proc_ending/4501/comm"
    meminfo 1500 100000
    sh "$TOOL" --mem-mb 1000 -- true >/dev/null 2>&1
    check "memory gate counts the ending scope (exit 4)" 4 $?
    meminfo 100000 100000

    # (c) no --wait and nothing else free: exit 3, the command does not run
    sh "$TOOL" --slots 1 -- touch "$T/ran_c" >"$T/c.out" 2>&1
    check "only slot is ending, no --wait: exit 3" 3 $?
    grep -q 'no free slot' "$T/c.out" && [ ! -e "$T/ran_c" ] && pass "usual 'no free slot' message, command not run" ||
        fail "ending slot, no --wait" "$(cat "$T/c.out")"

    # (b) all others held: --wait goes on waiting, then runs when the scope is gone
    sh "$TOOL" --slots 2 -- sh -c "$HOLD" sh "$T/e1" >/dev/null 2>&1 &
    HP=$!
    wait_for "$T/e1" 5 || fail "ending: filler holder did not start"
    sh "$TOOL" --slots 2 --wait 20 -- sh -c "$SAY" >"$T/e.out" 2>/dev/null &
    WP=$!
    sleep 2
    kill -0 "$WP" 2>/dev/null && pass "--wait: keeps waiting while the only other slot is ending" || fail "--wait: did not wait for the ending scope"
    gone 1
    wait "$WP"
    wrc=$?
    check "--wait: runs in slot 1 once its scope is gone" "0 1" "$wrc $(cat "$T/e.out")"
    kill -9 "$HP" 2>/dev/null

    # (d) failed unit: cleared with reset-failed for that unit only
    sleep 0.5
    unit 1 loaded failed
    got=$(sh "$TOOL" -- sh -c "$SAY" 2>/dev/null)
    check "failed unit: cleared and the slot used" 1 "$got"
    check "reset-failed names our own unit only" "${P}1.scope" "$(cat "$T/units/reset.log" 2>/dev/null)"
    unit 1 loaded failed
    : >"$T/units/stuck.${P}1.scope"
    got=$(sh "$TOOL" -- sh -c "$SAY" 2>/dev/null)
    check "failed unit that cannot be cleared: the next slot is taken" 2 "$got"
    echo "$PASSES $FAILS" >"$T/count"
)
read -r PASSES FAILS <"$T/count"

# 6e. left-over Xvfb: the run died, only its Xvfb keeps the scope. Stub systemctl with a cgroup per unit.
cat >"$T/fake-systemctl2" <<'EOF'
#!/bin/sh
U=${FAKE_UNITS:?}
noblock=
while :; do
    case $1 in --user) ;; --no-block) noblock=1 ;; *) break ;; esac
    shift
done
verb=$1
shift
case $verb in
show)
    props=
    while [ "$1" = -p ]; do props="$props $2"; shift 2; done
    first=1
    for u in "$@"; do
        load=not-found active=inactive inv=
        [ -f "$U/$u" ] && read -r load active inv <"$U/$u"
        [ "$first" -eq 1 ] || echo
        first=0
        for p in $props; do
            case $p in
            Id) echo "Id=$u" ;;
            LoadState) echo "LoadState=$load" ;;
            ActiveState) echo "ActiveState=$active" ;;
            InvocationID) echo "InvocationID=$inv" ;;
            ControlGroup) [ "$load" = not-found ] && echo "ControlGroup=" || echo "ControlGroup=/test/$u" ;;
            esac
        done
    done
    ;;
stop)
    echo "$noblock $*" >>"$U/stop.log"
    for u in "$@"; do echo 'not-found inactive' >"$U/$u"; done
    ;;
esac
EOF
chmod +x "$T/fake-systemctl2"
mkdir -p "$T/units2" "$T/proc_x"
(
    export FAKE_UNITS=$T/units2 EMU_SLOT_SYSTEMCTL=$T/fake-systemctl2 EMU_SLOT_SYSTEMD_RUN=$T/fake-systemd-run-units
    export EMU_SLOT_DIR=$T/slots_x EMU_SLOT_PROC=$T/proc_x EMU_SLOT_CGROOT=$T/cg EMU_SLOT_CGPROC=$T/cgproc
    P=copland-emu-slot
    SAY='echo $COPLAND_EMU_SLOT'
    N=0
    scope() { # scope SLOT ACTIVESTATE INVOCATION [PID:COMM...]
        k=$1
        echo "loaded $2 $3" >"$T/units2/$P$k.scope"
        shift 3
        mkdir -p "$T/cg/test/$P$k.scope"
        : >"$T/cg/test/$P$k.scope/cgroup.procs"
        for e in "$@"; do
            echo "${e%%:*}" >>"$T/cg/test/$P$k.scope/cgroup.procs"
            mkdir -p "$T/cgproc/${e%%:*}"
            echo "${e#*:}" >"$T/cgproc/${e%%:*}/comm"
        done
    }
    run() { got=$(sh "$TOOL" "$@" -- sh -c "$SAY" 2>"$T/x.err"); rc=$?; }
    stops() { if [ -f "$T/units2/stop.log" ]; then grep -c . "$T/units2/stop.log"; else echo 0; fi; }

    # default grace (20 s): a normal ending is not disturbed
    scope 1 active aaa 700:Xvfb
    run
    check "left-over Xvfb, first sight: slot skipped, nothing stopped" "0 2 0" "$rc $got $(stops)"
    sleep 3
    run
    check "left-over Xvfb, 3 s later (default 20 s): nothing stopped" "2 0" "$got $(stops)"

    export EMU_SLOT_XVFB_GRACE=2
    run
    check "left-over Xvfb past the grace time: stopped, slot 1 used" "0 1 1" "$rc $got $(stops)"
    check "the stop names our own unit only, without blocking" "1 ${P}1.scope" "$(cat "$T/units2/stop.log" 2>/dev/null)"
    check "one line reports the stop" 1 "$(grep -c "stopped ${P}1.scope: .*700:Xvfb" "$T/x.err")"

    # anything else in the scope: never touched, and --status names it
    scope 1 active bbb 701:Xvfb 702:python3
    run
    sleep 3
    run
    check "Xvfb + python3: not stopped, stays ENDING" "2 1" "$got $(stops)"
    sh "$TOOL" --status >"$T/x.status" 2>&1
    check "--status names the processes of an ENDING slot" 1 \
        "$(grep -c '^slot 1 .*ENDING.*processes: 701:Xvfb 702:python3' "$T/x.status")"
    scope 1 active ccc 703:dingusppc
    run; sleep 3; run
    check "emulator alone: not stopped" "2 1" "$got $(stops)"
    scope 1 active ddd
    run; sleep 3; run
    check "empty cgroup: not stopped" "2 1" "$got $(stops)"
    scope 1 deactivating eee 704:Xvfb
    run; sleep 3; run
    check "deactivating scope: not stopped again" "2 1" "$got $(stops)"

    # the grace time starts again after another process was seen, and for another scope of the same name
    scope 1 active fff 705:Xvfb
    run; sleep 3
    scope 1 active fff 705:Xvfb 706:python3
    run
    scope 1 active fff 705:Xvfb
    run
    check "other process seen in between: the grace time starts again" "2 1" "$got $(stops)"
    sleep 3
    scope 1 active ggg 707:Xvfb
    run
    check "new scope of the same name: the grace time starts again" "2 1" "$got $(stops)"

    # an idle scope above the slot that is taken is cleared too
    echo 'not-found inactive' >"$T/units2/${P}1.scope"
    scope 3 active hhh 708:Xvfb
    run; sleep 3; run
    check "idle scope in a higher slot is stopped while slot 1 is taken" "1 2" "$got $(stops)"

    # a slot whose run is alive (lock held) is never looked at
    sh "$TOOL" --slots 1 -- sh -c "$HOLD" sh "$T/x1" >/dev/null 2>&1 &
    HP=$!
    wait_for "$T/x1" 5 || fail "left-over Xvfb: holder did not start"
    scope 1 active iii 709:Xvfb
    run --slots 1; sleep 3; run --slots 1
    check "held slot with only Xvfb in its scope: not stopped" "3 2" "$rc $(stops)"
    kill -9 "$HP" 2>/dev/null
    sleep 0.5

    run --slots 1 --wait 15
    check "--wait: gets the slot once the left-over Xvfb is stopped" "0 1 3" "$rc $got $(stops)"
    echo "$PASSES $FAILS" >"$T/count"
)
read -r PASSES FAILS <"$T/count"

# 7. systemd-run missing is refused, never run uncapped
EMU_SLOT_SYSTEMD_RUN=/nonexistent/systemd-run sh "$TOOL" -- touch "$T/uncapped" >/dev/null 2>&1
check "missing systemd-run is refused with exit 5" 5 $?
[ -e "$T/uncapped" ] && fail "command ran uncapped" || pass "command was not run uncapped"

# 8. the real systemd-run --user --scope, when the host can do it
unset EMU_SLOT_SYSTEMD_RUN EMU_SLOT_MEMINFO
rm -rf "$T/slots"
if command -v systemd-run >/dev/null 2>&1 && systemd-run --user --scope -q -- true >/dev/null 2>&1; then
    export EMU_SLOT_UNIT_PREFIX=copland-emu-test$$-
    got=$(sh "$TOOL" --mem-mb 512 -- sh -c 'cg=$(sed "s/^0:://" /proc/self/cgroup); echo "$(cat /sys/fs/cgroup$cg/memory.max) $(cat /sys/fs/cgroup$cg/memory.swap.max) $COPLAND_EMU_DISPLAY"' 2>/dev/null)
    check "real systemd-run scope: MemoryMax 512 MB, no swap, display :51" "536870912 0 :51" "$got"
    # a run that leaves a process behind (without the slot's descriptor) keeps the scope loaded: slot 1 is ENDING
    sh "$TOOL" --mem-mb 512 -- sh -c 'sleep 8 9>&- >/dev/null 2>&1 &' >/dev/null 2>&1
    got=$(sh "$TOOL" --mem-mb 512 -- sh -c 'echo $COPLAND_EMU_SLOT' 2>/dev/null)
    check "real scope still ending: the next run takes slot 2" "0 2" "$? $got"
    got=$(sh "$TOOL" --slots 1 --wait 30 --mem-mb 512 -- sh -c 'echo $COPLAND_EMU_SLOT' 2>/dev/null)
    check "real scope: --wait gets slot 1 once the scope is gone" "0 1" "$? $got"
    # a left-over "Xvfb" (a shell of that name waiting on a fifo): stopped after the grace time
    printf '#!/bin/sh\nread -r x <"$1"\n' >"$T/Xvfb"
    chmod +x "$T/Xvfb"
    mkfifo "$T/xvfb.fifo"
    sh "$TOOL" --mem-mb 512 -- sh -c '"$1" "$2" 9>&- >/dev/null 2>&1 & sleep 1' sh "$T/Xvfb" "$T/xvfb.fifo" >/dev/null 2>&1
    got=$(EMU_SLOT_XVFB_GRACE=3 sh "$TOOL" --slots 1 --wait 30 --mem-mb 512 -- sh -c 'echo $COPLAND_EMU_SLOT' 2>"$T/real.err")
    check "real scope with only Xvfb left: stopped, slot 1 used" "0 1" "$? $got"
    check "real stop is reported once" 1 "$(grep -c "stopped ${EMU_SLOT_UNIT_PREFIX}1.scope: .*:Xvfb" "$T/real.err")"
else
    echo "SKIP: systemd-run --user --scope is not usable on this host; the real MemoryMax scope was NOT tested"
fi

echo "emu_slot test: $PASSES passed, $FAILS failed"
[ "$FAILS" -eq 0 ]
