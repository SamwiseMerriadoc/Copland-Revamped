#!/bin/sh
# test_cmpref.sh — CTest: cmprun's System 7.5.5 machines against made-up scripts, in a small made-up
# repository. usage: test_cmpref.sh CASE CMPRUN FAKE_QMON SOURCE_DIR WORK_DIR [FAKE_SCREEN]
# No emulator and no project image. The "ref68k" cases talk to fake_qmon's socket and need ImageMagick; the
# "refppc" case uses its own Xvfb on :98 with fake_screen's window. pgrep is replaced, so emulators running
# on the machine are neither seen nor touched.
set -eu
case=$1 cmprun=$2 qmon=$3 src=$4 work=$5/$1
[ "$(uname -s)" = Linux ] || exit 77 # tried on Linux only
# every one of them: "command -v a b c" succeeds when any one exists
have() { for t; do command -v "$t" >/dev/null 2>&1 || return 1; done; }
unset COPLAND_SCREENSHOT_ROOT COPLAND_NO_SCREENSHOT_ARCHIVE || true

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

rm -rf "$work"
mkdir -p "$work/bin" "$work/w/shots"
cd "$work" # the work folder is given as "w": a UNIX socket's path is short
repo=$work/repo
mkdir -p "$repo/tools/s755-reference/ppc" "$repo/tools/s755-reference/m68k" \
    "$repo/tests/b3_stress_suite/firmware" "$repo/tests/b3_native_reference/compare" \
    "$repo/tests/b3_stress_suite/reference"
: >"$repo/tests/b3_stress_suite/firmware/cst_firmware.fs" # what marks the repository
cp "$src/tests/b3_stress_suite/reference/"*.png "$repo/tests/b3_stress_suite/reference/"

running=1
[ "$case" != running ] || running=0
cat >bin/pgrep <<END
#!/bin/sh
case \$1 in -nx) echo 4242 ;; *) exit $running ;; esac
END
cat >bin/xdotool <<END
#!/bin/sh
echo "\$*" >>"$work/xdotool.log"
if [ "\$1" = search ]; then
    exec $(command -v xdotool || echo false) search --name DingusPPC
fi
exec $(command -v xdotool || echo false) "\$@"
END
script() { # script PATH, its body on stdin
    { echo '#!/bin/sh'; echo "echo \"\$(basename \"\$0\") \$*\" >>'$work/scripts.log'"; cat; } \
        >"$repo/tools/s755-reference/$1"
    chmod +x "$repo/tools/s755-reference/$1"
}
# a start that fails with something already running: a child that would sleep on
child="sleep 60 >/dev/null 2>&1 &
echo \$! >w/child.pid
exit 7"
boot68='exit 1'
[ "$case" = bootfail ] || boot68="
\"$qmon\" w/mon.sock '$work/qmon.log' >/dev/null 2>&1 &
echo \$! >w/fake.pid
echo \"\$DISK \$PRAM \$CD\" >'$work/bootenv'"
echo "$boot68" | script m68k/boot.sh
echo 'kill "$(cat w/fake.pid)"' | script m68k/stop.sh
for s in boot stop key type settleppc; do
    : | script ppc/$s.sh
done
case $case in
    bootchild68) echo "$child" | script m68k/boot.sh ;;
    bootchildppc) echo "$child" | script ppc/boot.sh ;;
esac
echo 'import -window "$(xdotool search --name DingusPPC | tail -1)" "$S755_PPC_WORK/shots/$1.png"' |
    script ppc/shot.sh
chmod +x bin/*

for f in s755_ref68k_programs_v1.img pram_programs_v1.img s755_reference_programs_v1.img nvram_256c_v1.bin \
    pram_256c_v1.bin; do
    echo "$f" >"w/$f"
done

cat >"$repo/tests/b3_native_reference/compare/scenarios.txt" <<'END'
scenario X-REF
boot one
  open <HD> | Some Folder
  key cmd+q
  text Ab .?
  click 200 150
  drag 100 100 140 160
  wiggle
  wait 1
  settle 3 1
  shot end
scenario X-PPC
boot one
  key cmd+opt+w
  key ret
  text hi
  shot before
  click 465 171 arrow@200,200
  wiggle
  shot after
scenario X-SLOW
boot settled
  settle 1200 3
boot typed
  text slow
boot keyed
  key esc
boot shown
  shot slow
END

PATH=$work/bin:$PATH
S755_68K_WORK=w S755_PPC_WORK=w COPLAND_REPO_ROOT=$repo CMPRUN_NO_XVFB=1 CMPRUN_PACE=0.05
CMPRUN_REF_DISPLAY=:98 DISPLAY=:98 # never a real display
export PATH S755_68K_WORK S755_PPC_WORK COPLAND_REPO_ROOT CMPRUN_NO_XVFB CMPRUN_PACE CMPRUN_REF_DISPLAY DISPLAY
unset COPLAND_EMU_SLOT || true
: >scripts.log
runs=$repo/build/compare/runs

if [ "$case" = usage ]; then
    for bad in "point" "point refppc 1" "point refppc 1 x" "point copland_pm7500 1 2" \
        "point ref68k 1 2 click 3" "menu 1" "menu 1 2 3"; do
        rc=0
        "$cmprun" $bad >out 2>&1 || rc=$?
        [ $rc = 2 ] || fail "'$bad' gave status $rc"
    done
    [ ! -s scripts.log ] || fail "a script ran"
    exit 0
fi

machine=ref68k scenario=X-REF want=0 mode=''
case $case in
    ref68k) have magick || have convert || exit 77 ;;
    running | bootfail | bootchild68) want=2 ;;
    ref68k_frozen) # the pointer never moves: a click that did not arrive must not pass
        have magick || have convert || exit 77
        want=2
        FAKE_QMON_FROZEN=1 && export FAKE_QMON_FROZEN
        ;;
    bootchildppc) machine=refppc scenario=X-PPC want=2 ;;
    signal) want=2 ;;
    timeout) # each of the PPC scripts runs past its limit once: the program that ran it is INVALID
        machine=refppc scenario=X-SLOW want=2
        CMPRUN_SCRIPT_LIMIT=2 && export CMPRUN_SCRIPT_LIMIT
        echo '[ "$1" != 1200 ] || exec sleep 4' | script ppc/settleppc.sh
        echo '[ "$1" != slow ] || exec sleep 4' | script ppc/type.sh
        echo '[ "$1" != Escape ] || exec sleep 4' | script ppc/key.sh
        echo 'case $1 in *slow) exec sleep 4 ;; esac' | script ppc/shot.sh
        ;;
    refppc | refppc_frozen)
        machine=refppc scenario=X-PPC want=1 mode=arrow # the window shows the Stop alert at first
        [ "$case" = refppc ] || mode=nocursor # no pointer to find
        screen=${6:-}
        [ -n "$screen" ] && have Xvfb xdotool import || exit 77
        [ ! -e /tmp/.X98-lock ] && [ ! -e /tmp/.X11-unix/X98 ] || exit 77 # someone else's display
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
        "$screen" "$repo/tests/b3_stress_suite/reference" "$work/screen.txt" $mode &
        spid=$!
        i=0
        until bin/xdotool search >/dev/null 2>&1; do
            i=$((i + 1))
            [ $i -lt 50 ] || fail "the window never appeared"
            sleep 0.1
        done
        ;;
    *) fail "unknown case" ;;
esac

rc=0
if [ "$case" = signal ]; then
    CMPRUN_PACE=1 "$cmprun" --machine $machine --scenario $scenario >out 2>&1 &
    pid=$!
    i=0
    until [ -s w/fake.pid ]; do
        i=$((i + 1))
        [ $i -lt 100 ] || fail "boot.sh never ran"
        sleep 0.1
    done
    sleep 1
    kill -TERM $pid
    wait $pid || rc=$?
else
    "$cmprun" --machine $machine --scenario $scenario >out 2>&1 || rc=$?
fi
[ $rc = $want ] || fail "exit status $rc, expected $want"

run=$(echo "$runs"/*)
result=$run/result.json
[ -f "$result" ] || fail "no result.json in $run"
has "$result" '"verdict_basis": "completion, boot, screenshots present, Stop-alert template on every screenshot, and '
rc2=0
"$cmprun" --verdict-only "$run" >verdict 2>&1 || rc2=$?
[ $rc2 = $want ] || fail "--verdict-only gave status $rc2"
if [ -s w/fake.pid ] && alive "$(cat w/fake.pid)"; then
    fail "the fake monitor is still running"
fi

case $case in
    ref68k_frozen | refppc_frozen)
        has out 'did not complete: SeekMissed: cursor not found at (.*) before click$'
        ;;
    timeout)
        for p in settled:settleppc typed:type keyed:key shown:shot; do
            has out "${p%:*}: INVALID did not complete: TimeoutExpired: ${p#*:}.sh did not end within 2 s$"
        done
        ;;
    running)
        has out 'one: INVALID did not complete: RuntimeError: an emulator is already running$'
        [ ! -s scripts.log ] || fail "a script ran, though another emulator is running"
        [ ! -e w/cmp_run.img ] || fail "the disk was copied"
        ;;
    bootfail)
        has out 'one: INVALID did not complete: CalledProcessError: boot.sh returned exit status 1$'
        lacks scripts.log 'stop.sh'
        ;;
    bootchild*)
        has out 'one: INVALID did not complete: CalledProcessError: boot.sh returned exit status 7$'
        [ -s w/child.pid ] || fail "boot.sh never started its child"
        ! alive "$(cat w/child.pid)" || { kill "$(cat w/child.pid)"; fail "the child is still running"; }
        if [ "$case" = bootchild68 ]; then
            has scripts.log 'stop.sh' # the container outlives its client
        else
            lacks scripts.log 'stop.sh'
        fi
        ;;
    signal)
        has "$result" 'KeyboardInterrupt'
        has scripts.log 'stop.sh'
        ;;
    ref68k)
        has out 'one: PASS $'
        has bootenv '^cmp_run.img cmp_pram.img none$'
        cmp -s w/cmp_run.img w/s755_ref68k_programs_v1.img || fail "the disk was not copied"
        has "$result" '"image": "s755_ref68k_programs_v1.img"'
        has "$result" '"step": "one:open:\[.<HD>., .Some Folder.\]"'
        has "$result" '"disks": \[\]'
        [ -f "$run/screenshots/one_end.png" ] || fail "no screenshot"
        has "$repo/screenshots/index.csv" 'one_end.png'
        for line in 'sendkey meta_l-alt-w' 'sendkey shift-m' 'sendkey meta_l-o' 'sendkey meta_l-q' \
            'sendkey shift-a' 'sendkey b' 'sendkey spc' 'sendkey dot' 'sendkey shift-slash' \
            'mouse_move 10 10' 'mouse_move -10 -10'; do
            has qmon.log "^$line\$"
        done
        has out '^at (20[01], 1[45][019]) target (200, 150) ok$'
        has out 'target (140, 160) ok$'
        [ "$(grep -c '^mouse_button 1$' qmon.log)" = 2 ] || fail "one press for the click, one for the drag"
        [ "$(grep -c '^mouse_button 0$' qmon.log)" = 2 ] || fail "two releases"
        has scripts.log 'stop.sh'
        ;;
    refppc)
        has out "one: FAIL Stop alert on \\['one_before.png'\\]$"
        has screen.txt '^dismissed '
        has out '^ok 465 171 at '
        cmp -s w/nvram.bin w/nvram_256c_v1.bin || fail "NVRAM not copied"
        has scripts.log '^boot.sh --hdd_img cmp_run.img$'
        has scripts.log '^key.sh Return$'
        has scripts.log '^type.sh hi$'
        has scripts.log '^settleppc.sh 300 4$'
        has xdotool.log '^keydown Alt_L$'
        has xdotool.log '^keydown Super_L$'
        has xdotool.log '^mousemove_relative -- 10 10$'
        "$cmprun" menu 100 200 >out 2>&1 || fail "menu"
        has out '^released at ([0-9]*, \(19[89]\|20[012]\))$'
        ;;
esac
