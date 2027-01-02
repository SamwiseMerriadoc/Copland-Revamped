#!/bin/sh
# test_cstd.sh — CTest: whole runs of cstd against fake_dingus, in a small made-up repository.
# usage: test_cstd.sh CASE CSTD FAKE_DINGUS SOURCE_DIR WORK_DIR [FAKE_SCREEN]
# No emulator and no project image; needs hfsutils (exit 77 without it). Only the "alert" cases use an X
# server: its own Xvfb on :97, with fake_screen's window in the emulator's place.
set -eu
case=$1 cstd=$2 fake=$3 src=$4 work=$5/$1
# every one of them: "command -v a b c" succeeds when any one exists
have() { for t; do command -v "$t" >/dev/null 2>&1 || return 1; done; }
command -v hformat >/dev/null 2>&1 || exit 77

fail() {
    echo "FAIL $case: $*" >&2
    sed 's/^/  | /' "$work/out" >&2 2>/dev/null || true
    exit 1
}
has() { grep -q -- "$2" "$1" || fail "'$2' not in $(basename "$1")"; }
lacks() { ! grep -q -- "$2" "$1" || fail "'$2' is in $(basename "$1")"; }
# still running: kill -0 succeeds and it is no zombie. Where process 1 never reaps orphans (a CI container started
# with "tail -f /dev/null"), a killed process stays in state Z, and kill -0 alone takes it for alive.
alive() {
    kill -0 "$1" 2>/dev/null || return 1
    if [ -r "/proc/$1/stat" ]; then
        state=$(cat "/proc/$1/stat" 2>/dev/null) || return 1
        state=${state##*\) } # the command name before it may hold spaces and parentheses
        [ "${state%% *}" != Z ]
    fi
}

. "$src/tests/unit/fake_repo.sh"

# pm7500 and pmg3dt type the firmware stage and the boot words (~13 s); the cases that are about the
# telemetry use pm7100, which boots the disk by itself.
screen_mode='' tries=1
mode=pass machine=pm7500 only=3,4,5,6,7,8,9,10,11,12,13,14 timeout=20 want=0 extra=''
case $case in
    pass) ;;
    fail) mode=fail machine=pm7100 want=1 ;;
    cst15) mode=cst15 machine=pm7100 only='' want=1 ;;
    pdm) machine=pm7100 ;;
    retrans) mode=retrans machine=pm7100 ;;
    decline) machine=pm7100 extra='--task-exception-reply decline --compact-result' ;;
    gossamer) machine=pmg3dt ;;
    hang) mode=hang machine=pm7100 timeout=3 want=1 ;;
    die) mode=die machine=pm7100 want=1 ;;
    nodisk | noresults) machine=pm7100 want=1 ;;
    noprompt) mode=noprompt want=1 ;;
    signal) mode=hang machine=pm7100 timeout=40 want=1 ;;
    alert) mode=alert machine=pm7100 only='' ;;
    alert_miss) mode=alert machine=pm7100 only='' screen_mode=miss tries=2 ;;
    alert_far) mode=alert machine=pm7100 only='' screen_mode=far ;;
    capture) mode=capture machine=pm7100 extra='--capture-halts-after capture.now --capture-reads 900:4,a0000:8' ;;
    runner) machine=pm7100 ;;
    assertctx) mode=assert machine=pm7100 extra='--capture-assert-context Triage[.]c' ;;
    damage) machine=pm7100 extra='--keep-disk none' want=1 ;;
    olddamage) machine=pm7100 ;;
    usage) ;;
    wrongonly) mode=other machine=pm7100 only=1,3 want=2 ;; # a runner that turns out to have two tests
    *) fail "unknown case" ;;
esac

COPLAND_REPO_ROOT=$repo CSTD_NO_XVFB=1 CSTD_DESKTOP_WAIT=1 CSTD_PACE=0.1 FAKE_DINGUS_MODE=$mode
export COPLAND_REPO_ROOT CSTD_NO_XVFB CSTD_DESKTOP_WAIT CSTD_PACE FAKE_DINGUS_MODE
if [ "$mode" = alert ]; then
    screen=${6:-}
    [ -n "$screen" ] && have Xvfb xdotool import || exit 77
    [ ! -e /tmp/.X97-lock ] && [ ! -e /tmp/.X11-unix/X97 ] || exit 77 # someone else's display
    COPLAND_EMU_DISPLAY=:97 DISPLAY=:97
    Xvfb :97 -screen 0 1024x768x24 >/dev/null 2>&1 &
    xvfb=$!
    spid=''
    trap 'kill $spid $xvfb 2>/dev/null || true; wait 2>/dev/null || true' EXIT
    i=0
    until [ -e /tmp/.X11-unix/X97 ]; do
        i=$((i + 1))
        [ $i -lt 50 ] || exit 77
        sleep 0.1
    done
    "$screen" "$src/tests/b3_stress_suite/reference" "$work/screen.txt" $screen_mode &
    spid=$!
    i=0
    until xdotool search --name DingusPPC >/dev/null 2>&1; do
        i=$((i + 1))
        [ $i -lt 50 ] || fail "the window never appeared"
        sleep 0.1
    done
fi
run_cstd() {
    "$cstd" "$@"
}

if [ "$case" = usage ]; then
    for bad in "--capture-reads 1" "--capture-assert-context (" "--capture-halts-after (" "--machine pm9999" "--keep-disk maybe" \
        "--only three" "--only 16" "--only 0" "--only 3,16 --no-build --image $image" "--ram-mb 96 --no-build --image $image" "--nonsense 1" "--model 9999/1"; do
        rc=0
        run_cstd $bad >"$work/out" 2>&1 || rc=$?
        [ $rc = 2 ] || fail "'$bad' gave status $rc"
    done
    run_cstd --capture-reads 1 >"$work/out" 2>&1 || true
    has "$work/out" "bad --capture-reads value"
    run_cstd --help >"$work/out" 2>&1 || fail "--help"
    has "$work/out" "Usage: cstd"
    [ ! -d "$repo/build/b2s_stress_env/runs" ] || fail "a refused command line made a run directory"
    # the three alert cases share an X display: run side by side they skip each other or time out
    grep -q 'cstd_alert cstd_alert_miss cstd_alert_far PROPERTIES RESOURCE_LOCK' "$src/CMakeLists.txt" ||
        fail "the alert cases are not locked"
    exit 0
fi

case $case in
    damage) FAKE_DINGUS_DAMAGE=1 && export FAKE_DINGUS_DAMAGE ;;
    nodisk) FAKE_DINGUS_LOSE_DISK=1 && export FAKE_DINGUS_LOSE_DISK ;;
    noresults) # a suite that reaches SUITE END and leaves no results file to read
        hmount "$image" >/dev/null
        hdel ":Mac OS Folder:Startup Items:CST Results"
        humount >/dev/null
        before=$(cksum <"$image")
        ;;
    olddamage)
        plant_old_fault
        before=$(cksum <"$image")
        ;;
esac
if [ "$case" = runner ] || [ "$case" = wrongonly ]; then # only --runner can supply one
    mv "$repo/build/cst/CSTRunner.bin" "$work/other.bin"
    extra="--runner $work/other.bin"
fi
set -- --machine $machine --image "$image" --no-build --timeout $timeout $extra
[ -z "$only" ] || set -- "$@" --only "$only"
rc=0
if [ "$case" = signal ]; then
    "$cstd" "$@" >"$work/out" 2>&1 & # not through run_cstd: $! must be cstd itself
    pid=$!
    i=0
    until grep -q 'last line before the end' "$work/out" 2>/dev/null; do
        i=$((i + 1))
        [ $i -lt 200 ] || fail "the guest never got that far"
        sleep 0.1
    done
    if [ -r /proc/self/comm ]; then
        [ "$(cat "/proc/$(cat "$repo"/build/b2s_stress_env/runs/*/fake_pid.txt)/comm")" = fake-emulator ] ||
            fail "the fake emulator must not be named like the real one"
    fi
    kill -TERM $pid
    wait $pid || rc=$?
else
    run_cstd "$@" >"$work/out" 2>&1 || rc=$?
fi
[ $rc = $want ] || fail "exit status $rc, expected $want"

run=$(echo "$repo"/build/b2s_stress_env/runs/*)
report=$run/cst_report.json result=$run/result.json
[ -f "$report" ] && [ -f "$result" ] || fail "reports missing in $run"
# no emulator left behind
if [ -f "$run/fake_pid.txt" ] && alive "$(cat "$run/fake_pid.txt")"; then
    fail "the emulator is still running"
fi
[ "$(cksum <"$image")" = "$before" ] || fail "the golden image changed"
# every picture is listed in result.json and archived under the (made-up) repository
case $case in
    die | noprompt | signal) ;;
    *)
        has "$result" '"name": "cst_final"'
        has "$result" '"status": "DESKTOP_OK"'
        [ -f "$run/screenshots/cst_final.png" ] || fail "no final screenshot"
        has "$repo/screenshots/index.csv" "cst_final.png"
        ;;
esac
[ ! -e "$run/cst_source.img" ] || fail "cst_source.img was kept"
has "$result" '"verdict_source": "cst_report.json"'
has "$report" '"source_image_sha256"'
has "$report" '"volume_check": {'
case $case in
    damage)
        has "$work/out" 'volume check: FAIL, 1 problem(s) the source image did not have'
        has "$work/out" 'NEW: \[bitmap-count\]'
        has "$report" '\[bitmap-count\] The volume header says'
        ;;
    olddamage)
        has "$report" '"source_problems": 1,'
        has "$report" '"disk_problems": 1,'
        has "$report" '"new": 0,'
        ;;
    nodisk) has "$work/out" 'volume check: FAIL, the post-run disk is missing' ;;
    *) has "$report" '"new": 0,' ;;
esac
if [ "$case" = wrongonly ]; then
    has "$work/out" 'cstd: --only 3: the LPR suite has 2 tests'
    has "$report" '"verdict": "FAIL"'
    exit 0
fi
if [ $want = 0 ]; then
    has "$report" '"verdict": "PASS"'
    has "$report" '"deleted": true'
    has "$result" '"verdict": "PASS"'
    [ ! -e "$run/scratch.img" ] && [ ! -e "$run/scratch.img.zst" ] || fail "a passing run kept its disk"
else
    has "$report" '"verdict": "FAIL"'
    [ -e "$run/scratch.img.zst" ] || [ -e "$run/scratch.img" ] || [ "$case" = noprompt ] || [ "$case" = nodisk ] ||
        fail "a failing run lost its disk"
fi

# exactly one ACK (type 2) per guest sequence number
if [ -s "$run/fake_replies.txt" ]; then
    twice=$(awk '$2 == 2 { print $1 }' "$run/fake_replies.txt" | sort | uniq -d)
    [ -z "$twice" ] || fail "ACKed twice: $twice"
fi

# the halt is sequence 7: ACK then op 105 with W=1 (propagate), or one type-0 decline and no ACK
halt_replies() {
    if [ "$case" = decline ]; then
        has "$run/fake_replies.txt" '^7 0 -1$'
        lacks "$run/fake_replies.txt" '^7 2 '
        has "$report" '"task_exception_reply": "decline"'
    else
        has "$run/fake_replies.txt" '^7 2 -1$'
        has "$run/fake_replies.txt" '^8 105 1$'
        has "$run/fake_replies.txt" '^2 105 0$'
    fi
}

case $case in
    pass | decline | retrans | gossamer)
        halt_replies
        has "$report" '"suite_end_seen": true'
        has "$report" '"task_halts_reported": 1'
        if [ "$case" = decline ]; then
            has "$result" '"halt_counts": \['
            lacks "$result" 'words_off6'
        else
            lacks "$result" 'halt_counts'
            has "$result" 'words_off6'
        fi
        has "$report" '"expected_unhandled": \['
        has "$report" '"unexpected": \[\]'
        has "$report" 'CST results from the disk'
        has "$result" '"duplicate": true'
        has "$result" 'caf\\u00e9'
        ;;
esac
case $case in
    pass | gossamer)
        has "$report" '\[CST\] CST-02 RESULT PASS ms=2'
        tr '\r' '\n' <"$run/fake_input.bin" >"$work/typed"
        has "$work/typed" '^decimal 134217728 value cst-ram$'
        # back to hex after cst02, before the boot words
        awk '$0 == "cst02" { a = 1 } a && $0 == "hex" { found = 1 } END { exit !found }' "$work/typed" ||
            fail "no 'hex' after cst02"
        cmp -s "$run/nvram.bin" "$repo/build/b2s_stress_env/golden/nvram.bin" || fail "NVRAM not seeded"
        ;;
    pdm)
        halt_replies
        has "$report" '"not_applicable"'
        has "$report" '"ram_note": "128 MB in SIMMs + 8 MB on the board"'
        has "$report" '"firmware_lines": \[\]'
        has "$work/out" 'CST-01 N/A'
        [ ! -e "$run/nvram.bin" ] || fail "a PDM board got NVRAM"
        ;;
    fail)
        halt_replies
        has "$report" '"CST-07"'
        has "$work/out" "failed: \['CST-07'\]"
        ;;
    cst15)
        has "$report" '"alert_shown": false'
        has "$report" '"snapshot": "cst15_alert_5.png"'
        has "$report" 'CST-15.*\|host alert check: FAIL'
        has "$report" '"cst15_alert_check"'
        has "$work/out" "failed: \['CST-15'\]"
        has "$work/out" "missing: none"
        has "$run/fake_argv.txt" 'hdd_img'
        ;;
    hang)
        has "$report" '"suite_end_seen": false'
        lacks "$report" '"host_error"'
        ;;
    alert*)
        has "$work/screen.txt" '^dismissed '
        has "$report" '"alert_shown": true'
        has "$report" '"dismissed": true'
        has "$report" "\"dismiss_tries\": $tries"
        has "$report" '"snapshot_after": "cst15_alert_dismissed'
        has "$work/out" "shown=True {'stop_icon': (154, 102), 'type1_line': (209, 118)} dismissed=True tries=$tries -> PASS"
        ;;
    capture)
        has "$result" '"halt_context": {'
        has "$result" '"name": "Crashes"'
        has "$result" '"0x000a0000": "0001020304050607"'
        has "$result" '"saved_lr_in_frame": "0x00003000"'
        has "$run/fake_replies.txt" '^43 2 -1$'
        has "$run/fake_replies.txt" '^44 105 1$'
        ;;
    assertctx)
        has "$result" '"assert_context": {'
        has "$result" '"name": "Crashes"'
        has "$result" '"saved_lr_in_frame": "0x00003000"'
        lacks "$result" '"halt_context"'
        # ACK before the reads, Continue (run) after them
        has "$run/fake_replies.txt" ' 2 -1$'
        awk '$2 == 201 { read = NR } $2 == 105 { last = NR } END { exit !(read && last > read) }' \
            "$run/fake_replies.txt" || fail "the message was continued before the reads"
        ;;
    noresults)
        has "$report" '"results_file": null'
        has "$work/out" 'VERDICT FAIL (the results file was not read back)'
        ;;
    die)
        has "$report" '"host_error": "the emulator exited (status 9'
        has "$result" 'CST-03 RESULT PASS before the end'
        ;;
    noprompt)
        has "$report" '"host_error"'
        ;;
    signal)
        has "$report" '"host_error": "interrupted by a signal"'
        ;;
esac
