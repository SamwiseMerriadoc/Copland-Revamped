#!/bin/sh
# test_copland_play.sh — CTest: copland_play's sessions against fake_dingus in a small made-up repository.
# No emulator, no X server, no project image.
# usage: test_copland_play.sh CASE COPLAND_PLAY FAKE_DINGUS WORK_DIR
set -eu
case=${1:?} play=${2:?} fake=${3:?} work=${4:?}/${1:?}
[ "$(uname -s)" = Linux ] || exit 77 # reads /proc, needs flock(1)
command -v flock >/dev/null 2>&1 || exit 77

pids=''
fail() {
    echo "FAIL $case: $*" >&2
    sed 's/^/  | /' "$work/out" >&2 2>/dev/null || true
    exit 1
}
has() { grep -q -- "$2" "$1" || fail "'$2' not in $(basename "$1")"; }
lacks() { ! grep -q -- "$2" "$1" || fail "'$2' is in $(basename "$1")"; }
# alive PID - runs and is not a zombie
alive() { [ -r "/proc/$1/stat" ] && ! grep -q ') Z ' "/proc/$1/stat"; }
# within SECONDS COMMAND... - waits until the command succeeds
within() {
    n=$(($1 * 10))
    shift
    until "$@" 2>/dev/null; do
        n=$((n - 1))
        [ $n -gt 0 ] || return 1
        sleep 0.1
    done
}
dead() { ! alive "$1"; }
# only processes this test started: copland_play's and the fake emulators of its made-up repository
cleanup() {
    for p in $pids $(cat "$work"/data/copland-play/*/fake_pid.txt 2>/dev/null); do
        kill -9 "$p" 2>/dev/null || true
    done
}
trap cleanup EXIT

rm -rf -- "${work:?}"
repo=$work/repo
mkdir -p "$repo/third_party/dingusppc/build/bin" "$repo/assets/disk-images" "$repo/assets/rom" "$work/data"
cp "$fake" "$repo/third_party/dingusppc/build/bin/dingusppc"
for r in '1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2' '1995-01 - 9B7A3AAD - Power Mac 7100 (newer)' \
    '1997-11 - 79D68D63 - Power Mac G3 desktop'; do
    echo rom >"$repo/assets/rom/$r.ROM"
done
for m in pm7500 pm7100 gossamer; do
    head -c 65536 /dev/zero >"$repo/assets/disk-images/copland_b3_piedmont_256mb_$m.img"
done
export COPLAND_REPO_ROOT="$repo" XDG_DATA_HOME="$work/data" HOME="$work" DISPLAY=:0
state=$work/data/copland-play

# start MACHINE MODE ARGS... - copland_play in the background (its pid in $pid); fd 9 holds a lock, as
# tools/scripts/emu_slot.sh's slot does
start() {
    machine=$1 mode=$2
    shift 2
    rm -f -- "${state:?}/${machine:?}/fake_pid.txt"
    (
        flock -n 9 || exit 9
        FAKE_DINGUS_MODE=$mode exec "$play" --machine "$machine" --skip-disk-check "$@"
    ) 9>>"$work/slot-$machine.lock" >"$work/out" 2>&1 &
    pid=$!
    pids="$pids $pid"
}
emulator() { # waits for the fake and sets $emu
    within 10 test -s "$state/$1/fake_pid.txt" || fail "no emulator"
    emu=$(cat "$state/$1/fake_pid.txt")
}
connected() { within 10 grep -q 'serial socket connected' "$state/$1-nub.log" || fail "not connected"; }
ends() { # ends STATUS SECONDS
    within "$2" dead "$pid" || fail "copland_play still runs"
    rc=0
    wait "$pid" || rc=$?
    [ $rc = "$1" ] || fail "status $rc, expected $1"
}

case $case in
    signals)
        for sig in HUP QUIT TERM; do
            start pm7100 idle
            emulator pm7100
            connected pm7100
            kill -$sig "$pid"
            ends 0 10
            within 3 dead "$emu" || fail "SIG$sig left the emulator running"
            : >"${state:?}/pm7100-nub.log"
        done
        ;;
    killed)
        start pm7100 idle
        emulator pm7100
        connected pm7100
        [ "$(cat "$state/pm7100/fake_fds.txt")" = "0 0" ] ||
            fail "the emulator inherited descriptors or an ignored SIGPIPE: $(cat "$state/pm7100/fake_fds.txt")"
        kill -9 "$pid"
        within 3 dead "$emu" || fail "the emulator outlived a killed copland_play"
        flock -n "$work/slot-pm7100.lock" true || fail "the slot lock is still held"
        flock -n "$state/pm7100.lock" true || fail "the session lock is still held"
        ;;
    second)
        start pm7100 idle
        first=$pid
        emulator pm7100
        connected pm7100
        before=$emu
        echo changed >"$state/pm7100.img"
        rc=0
        FAKE_DINGUS_MODE=ends timeout 30 "$play" --machine pm7100 --fresh --skip-disk-check >"$work/second" 2>&1 ||
            rc=$?
        cp "$work/second" "$work/out"
        [ $rc = 1 ] || fail "the second session gave status $rc"
        has "$work/out" "a session for pm7100 is already running on this data folder (process $first,"
        [ "$(cat "$state/pm7100.img")" = changed ] || fail "the second session touched the disk"
        [ -S "$state/pm7100/dingussocket" ] || fail "the second session removed the socket"
        alive "$before" || fail "the first emulator is gone"
        start pm7500 idle # another machine is its own session
        emulator pm7500
        ;;
    close)
        start pm7100 close
        ends 0 10
        has "$state/pm7100-nub.log" 'emulator exited (status 0)'
        lacks "$state/pm7100-nub.log" 'emulator reaped' # a reaped process is not signalled again
        ;;
    noisy)
        start pm7500 noisy
        ends 1 30
        has "$state/pm7500-nub.log" 'line 399'
        lacks "$state/pm7500-nub.log" 'line 000'
        ;;
    stopwait)
        start pm7100 nosocket
        emulator pm7100
        kill -TERM "$pid"
        ends 0 3
        within 3 dead "$emu" || fail "the emulator was left running"
        start pm7100 ends
        ends 1 4
        ;;
    linked)
        golden=$repo/assets/disk-images/copland_b3_piedmont_256mb_pm7100.img
        sum=$(cksum <"$golden")
        mkdir -p "$state"
        for kind in symbolic hard; do
            for fresh in --fresh ''; do
                rm -f -- "${state:?}/pm7100.img"
                if [ $kind = symbolic ]; then
                    ln -s "$golden" "$state/pm7100.img"
                else
                    ln "$golden" "$state/pm7100.img"
                fi
                start pm7100 ends $fresh
                ends 1 10
                [ "$(cksum <"$golden")" = "$sum" ] || fail "the golden image was written"
                has "$work/out" 'Rule 15'
            done
        done
        ;;
    unreadable)
        start pmg3dt idle # no HFS volume on the image; --skip-disk-check boots it all the same
        emulator pmg3dt
        connected pmg3dt
        has "$work/out" 'cannot be read; booting it'
        kill -TERM "$pid"
        ends 0 15
        ;;
    *) fail "unknown case" ;;
esac
