#!/bin/sh
# test_cmprun.sh — CTest: whole runs of cmprun against fake_dingus, in a small made-up repository.
# usage: test_cmprun.sh CASE CMPRUN FAKE_DINGUS SOURCE_DIR WORK_DIR [FAKE_SCREEN]
# No emulator and no project image; needs hfsutils (exit 77 without it). The "screen" cases use their own
# Xvfb on :98 with fake_screen's window in the emulator's place; the others use no X server.
set -eu
case=$1 cmprun=$2 fake=$3 src=$4 work=$5/$1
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
mkdir -p "$repo/tests/b3_native_reference/compare" "$repo/build/busprobe"
cp "$repo/build/cst/CSTRunner.bin" "$repo/build/busprobe/BusErrProbe.bin"

# the scenario file of the real tree must be readable; the runs use a short one of their own
list=$repo/tests/b3_native_reference/compare/scenarios.txt
cp "$src/tests/b3_native_reference/compare/scenarios.txt" "$list"
COPLAND_REPO_ROOT=$repo CMPRUN_NO_XVFB=1 CMPRUN_DESKTOP_WAIT=1 CMPRUN_PACE=0.05
# a slot: no search for other emulators, and no shared display
COPLAND_EMU_SLOT=1
export COPLAND_REPO_ROOT CMPRUN_NO_XVFB CMPRUN_DESKTOP_WAIT CMPRUN_PACE COPLAND_EMU_SLOT
unset COPLAND_SEEK_POLICY || true
runs=$repo/build/compare/runs

if [ "$case" = usage ]; then
    "$cmprun" --dump-scenarios >"$work/out" 2>&1 || fail "scenarios.txt"
    has "$work/out" 'X-MDPC.mdpc	click	323	334	arrow@200,334'
    has "$work/out" 'cw.again	text	Second launch.'
    has "$work/out" 'mdp.first	click	489	334	arrow'
    has "$work/out" 'X-MENUS.menus	shot	menu_switcher'
    has "$work/out" 'X-MENUCMD.about	drag	22	10	22	30'
    has "$work/out" 'X-MENUCMD.find	key	cmd+f'
    [ "$(grep '^X-MENUS[.]menus	shot' "$work/out" | grep -vc menu_none)" = 8 ] || fail "not eight menus"
    [ "$(grep '^X-MENUCMD[.][a-z]*	shot' "$work/out" | grep -vc cmd_start)" = 7 ] || fail "not seven menu commands"
    for bad in "--scenario A-01" "--machine copland_pm9999 --scenario A-01" "--machine ref99 --scenario A-01" \
        "--machine copland_pm7500 --scenario A-07" "--machine copland_pm7500 --scenario A-01 --programs nope" \
        "--machine copland_pm7500 --scenario A-01 --keep-disks maybe" \
        "--machine copland_pm7500 --scenario A-05 --programs bep,nosuch" "--nonsense 1" \
        "--machine copland_pm7500 --scenario A-05 --programs ," "--machine copland_pm7500 --scenario A-01 --programs ," "--model 9999/1 --scenario A-01"; do
        rc=0
        "$cmprun" $bad >"$work/out" 2>&1 || rc=$?
        [ $rc = 2 ] || fail "'$bad' gave status $rc"
    done
    printf 'scenario A-03\nboot a\n  clik 1 2\n' >"$list"
    rc=0
    "$cmprun" --dump-scenarios >"$work/out" 2>&1 || rc=$?
    [ $rc = 1 ] || fail "a bad scenario file gave status $rc"
    has "$work/out" 'line 3'
    printf 'scenario A-03\nboot a\n  click 1 2 dubble\n' >"$list"
    rc=0
    "$cmprun" --dump-scenarios >"$work/out" 2>&1 || rc=$?
    [ $rc = 1 ] || fail "an unknown click word gave status $rc"
    has "$work/out" 'line 3: cannot read'
    # a guest that hangs is noticed by a pointer step or a compared picture: every recipe has one
    "$cmprun" --help >"$work/out" 2>&1 || fail "--help"
    has "$work/out" 'after the last compared picture still passes'
    cp "$src/tests/b3_native_reference/compare/scenarios.txt" "$list"
    "$cmprun" --dump-scenarios >"$work/out" 2>&1 || fail "scenarios.txt"
    has "$work/out" 'A-04.tt	ref click	252	144	up'
    has "$work/out" 'A-04.tt	copland shows	tt_cpus|a04_cpus_copland.png'
    blind=$(awk -F'\t' '$1 == "program" { all[$2] = 1; next } $1 == "boot" { all[$2] = 1; next } $1 == "order" { next }
        { split($1, p, "."); key = ($1 in all) ? $1 : p[1]; sub(/^(copland|ref) /, "", $2) }
        $2 ~ /^(click|drag|changed|shows)$/ { seen[key] = 1 }
        END { for (k in all) if (!(k in seen)) print k }' "$work/out")
    [ -z "$blind" ] || fail "no pointer step and no compared picture: $blind"
    [ ! -d "$runs" ] || fail "a refused command line made a run directory"
    exit 0
fi

cat >"$list" <<'END'
program one First program
path <HD> | Folder | One
first
  text ab.
  key cmd+q
  wait 1
  settle 1 1
  shot launch
again
  shot again
program two Second program
path <HD> | Folder | Two
first
  shot launch
scenario A-05
boot bep
  install busprobe | :BusErrProbe: | Probe Copy
  extract :*:CST Results
  open <HD> | BusErrProbe
  shot alert
scenario X-TEXT
boot lacks
  extract :Mac OS Folder:Startup Items:CST Results
  contains Copland B3 round trip HyperCard
boot holds
  extract :Mac OS Folder:Startup Items:CST Results
  contains results from the disk
boot start
  extract :Mac OS Folder:Startup Items:CST Results
  contains ^CST results
boot late
  extract :Mac OS Folder:Startup Items:CST Results
  contains ^results from the disk
boot part
  extract :Mac OS Folder:Startup Items:CST Results
  extract :Mac OS Folder:Startup Items:Not There
scenario X-CLICK
boot click
  click 100 100
  shot never
scenario X-SCREEN
boot s
  wiggle
  shot before
  click 465 171
  settle 20 2
  shot after
  changed before after 100
scenario X-ARROW
boot s
  click 465 171 arrow@1,1
  shot after
scenario X-DRAG
boot s
  drag 100 100 140 150
  click 200 200 down
  click 210 210 up
  click 220 220 double
  click 230 230 home
  shot end
scenario X-SAME
boot s
  shot before
  shot after
  changed before after 1
  shot never
scenario X-SHOWS
boot s
  shot before
  ref shows before none.png
  shows before absent.png
  shot never
scenario X-LOST
boot s
  shot before
scenario X-HELD
boot s
  click 100 100 down
  click 110 150 down
  click 120 160 up
  click 200 200 down
  drag 1 40 2 40
  click 210 210 up
END

mode=compare machine=pm7100 scenario=A-01 want=0 extra='' cursor=''
case $case in
    pass) ;;
    noarchive) COPLAND_NO_SCREENSHOT_ARCHIVE=1 && export COPLAND_NO_SCREENSHOT_ARCHIVE ;;
    of105) machine=pm7500 extra='--programs two' ;;
    keepall) machine=pm7100 extra='--keep-disks all' ;;
    keepnone) extra='--programs two --keep-disks none' mode=pass want=1 ;;
    halts) mode=pass extra='--programs two' want=1 ;;
    damage) extra='--programs two --keep-disks none' want=1 ;;
    olddamage) extra='--programs two' ;;
    noalert) scenario=A-05 want=1 ;;
    text) scenario=X-TEXT want=1 ;;
    thousands) extra='--programs two' want=2 ;;
    nopanel) extra='--programs two' want=2 ;;
    noprompt) mode=noprompt machine=pm7500 extra='--programs two' want=2 ;;
    screen_noseek) scenario=X-CLICK cursor=nocursor want=2 ;;
    signal) mode=compare want=2 ;;
    signal_late) want=2 ;; # the signal arrives while the first program's machine is being ended
    signal_last) extra='--programs two' want=2 ;; # or the last one's
    baddisk) want=2 ;;
    gone) mode=gone want=2 ;; # the emulator ends while the first program runs
    unchanged) scenario=X-SAME want=2 ;;
    notshown) scenario=X-SHOWS want=2 ;;
    nodisk) scenario=X-LOST want=2 ;;
    screen) scenario=X-SCREEN want=1 ;;
    screen_bep) scenario=A-05 ;;
    screen_arrow) scenario=X-ARROW cursor=arrow ;;
    screen_drag) scenario=X-DRAG want=1 ;;
    screen_held) scenario=X-HELD want=2 ;;
    *) fail "unknown case" ;;
esac
FAKE_DINGUS_MODE=$mode
export FAKE_DINGUS_MODE
case $case in
    damage) FAKE_DINGUS_DAMAGE=1 && export FAKE_DINGUS_DAMAGE ;;
    nodisk) FAKE_DINGUS_LOSE_DISK=1 && export FAKE_DINGUS_LOSE_DISK ;;
    notshown) # any picture that the made-up guest does not draw
        mkdir -p "$repo/tests/b3_native_reference/compare/reference"
        cp "$src/tests/b3_stress_suite/reference/cst15_alert_stop_icon.png" \
            "$repo/tests/b3_native_reference/compare/reference/absent.png"
        ;;
    thousands) FAKE_DINGUS_LEVELS=32 && export FAKE_DINGUS_LEVELS ;;
    nopanel) # a disk from before "Sounds & Monitors"
        hmount "$image" >/dev/null
        hdel ":Mac OS Folder:Control Panels:Sounds & Monitors"
        humount >/dev/null
        before=$(cksum <"$image")
        ;;
    olddamage)
        plant_old_fault
        before=$(cksum <"$image")
        ;;
    signal_late | signal_last) FAKE_DINGUS_STOP_PARENT=1 && export FAKE_DINGUS_STOP_PARENT ;;
    baddisk) # no partition map: the readers refuse it
        dd if=/dev/zero of="$image" bs=1024 count=64 2>/dev/null
        before=$(cksum <"$image")
        ;;
esac

case $case in
    screen*)
        screen=${6:-}
        [ -n "$screen" ] && have Xvfb xdotool import || exit 77
        [ ! -e /tmp/.X98-lock ] && [ ! -e /tmp/.X11-unix/X98 ] || exit 77 # someone else's display
        COPLAND_EMU_DISPLAY=:98 DISPLAY=:98
        Xvfb :98 -screen 0 1024x768x24 >/dev/null 2>&1 &
        xvfb=$!
        spid=''
        trap 'kill $spid $xvfb 2>/dev/null || true; wait 2>/dev/null || true' EXIT
        i=0
        until [ -e /tmp/.X11-unix/X98 ]; do
            i=$((i + 1))
            [ $i -lt 50 ] || exit 77
            sleep 0.1
        done
        "$screen" "$src/tests/b3_stress_suite/reference" "$work/screen.txt" $cursor &
        spid=$!
        i=0
        until xdotool search --name DingusPPC >/dev/null 2>&1; do
            i=$((i + 1))
            [ $i -lt 50 ] || fail "the window never appeared"
            sleep 0.1
        done
        ;;
esac

set -- --machine copland_$machine --scenario $scenario --copland-image "$image" $extra
rc=0
if [ "$case" = signal ]; then
    CMPRUN_PACE=20 "$cmprun" "$@" >"$work/out" 2>&1 &
    pid=$!
    i=0
    until ls "$repo"/build/b2s_stress_env/runs/*/fake_replies.txt >/dev/null 2>&1; do
        i=$((i + 1))
        [ $i -lt 200 ] || fail "the emulator never started"
        sleep 0.1
    done
    sleep 1
    kill -TERM $pid
    wait $pid || rc=$?
else
    "$cmprun" "$@" >"$work/out" 2>&1 || rc=$?
fi
[ $rc = $want ] || fail "exit status $rc, expected $want"

run=$(echo "$runs"/*)
result=$run/result.json
[ -f "$result" ] || fail "no result.json in $run"
case $run in
    */*_copland_${machine}_slot1) ;;
    *) fail "run folder $run" ;;
esac
for d in "$repo"/build/b2s_stress_env/runs/*; do
    [ -f "$d/result.json" ] || fail "no session report in $d"
    has "$d/result.json" '"probe": "compare"'
    if [ -f "$d/fake_pid.txt" ] && alive "$(cat "$d/fake_pid.txt")"; then
        fail "the emulator is still running"
    fi
done
[ "$(cksum <"$image")" = "$before" ] || fail "the image changed"
[ ! -e "$run/copland_source.img" ] || fail "copland_source.img was kept"
has "$result" '"verdict_basis"'
# the verdict read back from the finished run is the run's
rc2=0
"$cmprun" --verdict-only "$run" >"$work/verdict" 2>&1 || rc2=$?
[ $rc2 = $want ] || fail "--verdict-only gave status $rc2"

case $case in
    gone)
        has "$work/out" 'one: INVALID did not complete: RuntimeError: the emulator ended'
        ;;
    unchanged)
        has "$work/out" 's: INVALID did not complete: Unchanged: before and after differ in 0 pixels, not 1'
        lacks "$result" 's:shot:never'
        ;;
    notshown)
        has "$work/out" 's: INVALID did not complete: NotShown: before does not show absent.png'
        lacks "$result" 's:shot:never'
        ;;
    nodisk)
        has "$work/out" 's: INVALID did not complete: the disk is gone after the run: no volume check'
        ;;
    signal_late)
        has "$result" '"interrupted": true'
        has "$work/out" 'one: PASS $'
        has "$work/out" 'two: INVALID did not complete: not run: the run was interrupted by a signal'
        has "$work/out" 'VERDICT INVALID'
        ;;
    signal_last)
        has "$result" '"interrupted": true'
        has "$work/out" 'two: PASS $'
        has "$work/out" 'VERDICT INVALID'
        ;;
    baddisk)
        has "$work/out" 'one: INVALID did not complete: RuntimeError: cannot read the disk: .*Apple Device'
        has "$work/out" 'two: INVALID did not complete: RuntimeError: cannot read the disk'
        ;;
    pass)
        has "$work/out" 'one: PASS $'
        has "$work/out" 'two: PASS $'
        has "$work/out" 'VERDICT PASS  result:'
        has "$work/out" 'NUB x1: Assert Failed'
        has "$work/out" 'done (1 steps with notable nub output)'
        has "$result" '"step": "one_a01:open:\[.<HD>., .Folder., .One.\]"'
        has "$result" '"step": "one_a01:key:cmd+q"'
        has "$result" '"step": "one_a02:shot:again"'
        has "$result" '"step": "set_256_colors"'
        has "$result" '"panel": "Sounds & Monitors"'
        lacks "$work/out" 'Monitors panel'
        has "$result" '"nub_messages": 1'
        has "$result" '"deleted": true'
        [ -f "$run/screenshots/one_a01_launch.png" ] || fail "no screenshot"
        has "$repo/screenshots/index.csv" 'cmp_one_a01_launch.png'
        has "$work/verdict" '^one      PASS    $'
        "$cmprun" montage "$run" --out "$work/mont" >"$work/out" 2>&1 || ! command -v convert >/dev/null 2>&1 ||
            fail "montage"
        ;;
    noarchive)
        [ -f "$run/screenshots/one_a01_launch.png" ] || fail "no screenshot in the run"
        [ ! -e "$repo/screenshots" ] || fail "archived although COPLAND_NO_SCREENSHOT_ARCHIVE is 1"
        ;;
    keepall)
        for d in "$repo"/build/b2s_stress_env/runs/*; do
            [ -e "$d/scratch.img.zst" ] || [ -e "$d/scratch.img" ] || fail "--keep-disks all lost a disk"
        done
        lacks "$result" '"deleted": true,'
        ;;
    keepnone)
        for d in "$repo"/build/b2s_stress_env/runs/*; do
            [ ! -e "$d/scratch.img.zst" ] && [ ! -e "$d/scratch.img" ] || fail "--keep-disks none kept a disk"
        done
        ;;
    of105)
        has "$result" '"booted": true'
        tr '\r' '\n' <"$(echo "$repo"/build/b2s_stress_env/runs/*/fake_input.bin)" >"$work/typed"
        has "$work/typed" 'scsi/sd@0'
        cmp -s "$(echo "$repo"/build/b2s_stress_env/runs/*/nvram.bin)" "$repo/build/b2s_stress_env/golden/nvram.bin" ||
            fail "NVRAM not seeded"
        ;;
    halts)
        has "$work/out" 'two: FAIL 1 task halts; 1 unhandled-exception nub messages$'
        has "$result" '"kept": '
        d=$(echo "$repo"/build/b2s_stress_env/runs/*)
        [ -e "$d/scratch.img.zst" ] || [ -e "$d/scratch.img" ] || fail "a failing run lost its disk"
        # propagate: ACK, then Continue with W=1, once per sequence number
        has "$d/fake_replies.txt" ' 105 1$'
        [ -z "$(awk '$2 == 2 { print $1 }' "$d/fake_replies.txt" | sort | uniq -d)" ] || fail "ACKed twice"
        ;;
    damage)
        has "$work/out" 'volume check: FAIL, 1 problem(s) the source image did not have'
        has "$work/out" 'two: FAIL volume check: 1 new problem(s): \[bitmap-count\]'
        has "$result" '"volume_check": {'
        d=$(echo "$repo"/build/b2s_stress_env/runs/*)
        [ -e "$d/scratch.img.zst" ] || [ -e "$d/scratch.img" ] || fail "a damaged disk was not kept"
        ;;
    olddamage)
        has "$work/out" 'two: PASS $'
        has "$result" '"source_problems": 1,'
        has "$result" '"new": 0,'
        ;;
    text)
        has "$work/out" "lacks: FAIL no extracted file holds 'Copland B3 round trip HyperCard'\$"
        has "$work/out" 'holds: PASS $'
        has "$work/out" 'start: PASS $'
        has "$work/out" "late: FAIL not every extracted file begins with 'results from the disk'\$"
        has "$work/out" 'part: INVALID files not read back: only 1 of 2 files are on the disk'
        has "$work/verdict" '^lacks    FAIL '
        ;;
    noalert)
        has "$work/out" 'bep: FAIL expected crash alert never appeared$'
        has "$result" '"busprobe -> :BusErrProbe:Probe Copy"'
        has "$result" '"files": \['
        has "$result" '"path": ":Mac OS Folder:Startup Items:CST Results"'
        has "$result" '"copland_source": {'
        has "$work/out" 'file :Mac OS Folder:Startup Items:CST Results .* markers \[\]'
        [ -f "$run/extracted/Mac OS Folder__Startup Items__CST Results.bin" ] || fail "not extracted"
        ;;
    thousands)
        has "$work/out" 'two: INVALID did not complete: .*the screen is not at 256 colours: .* 32/32/32 levels'
        ;;
    nopanel)
        has "$work/out" 'the disk has no "Sounds & Monitors"'
        [ ! -e "$repo"/build/b2s_stress_env/runs/*/fake_pid.txt ] || fail "the emulator was started"
        ;;
    noprompt)
        # as in Python the boot goes on to the Monitors step, fails there and its records are lost
        has "$work/out" 'two: INVALID did not complete: .*; no successful boot recorded$'
        ;;
    screen_noseek)
        has "$work/out" 'click not done, step INVALID'
        has "$result" '"error": "SeekMissed: cursor not found at (100,100) before click"'
        has "$work/out" 'click: INVALID did not complete: SeekMissed'
        lacks "$result" 'click:shot:never'
        ;;
    signal)
        has "$result" 'KeyboardInterrupt'
        has "$result" 'not run: the run was interrupted by a signal'
        ;;
    screen)
        has "$work/screen.txt" '^dismissed '
        has "$work/out" "s: FAIL Stop alert on \['s_before.png'\]$"
        ;;
    screen_bep)
        has "$work/out" 'bep: PASS $'
        ;;
    screen_arrow)
        has "$work/screen.txt" '^dismissed '
        lacks "$work/out" 'missed'
        has "$work/out" 's: PASS $'
        ;;
    screen_drag)
        lacks "$work/out" 'seek to'
        has "$result" '"completed": true'
        ;;
    screen_held)
        # the held moves and the release work; a drag while the button is down is refused
        lacks "$work/out" 'seek to'
        has "$work/out" 'still held from click.200, 200, down.: a drag is not possible'
        ;;
esac
