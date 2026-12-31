#!/usr/bin/env bash
# WS-R, resource fuzzing on file open (WSS, ADR-0012, design §4.2; 2026-12-20): one machine.
#
# usage: [WSR_IMAGE=IMAGE] tests/wss/wsr/run_wsr.sh <pm7500|pmg3dt|pm7100> [--exclude CASE]... | [--only CASE]... [run_cst.py args]
#
#  WSR_IMAGE (optional): the source image to copy in place of the golden, for a staged image before
#  promotion (the gate, ADR-0012). It is only read. Example:
#    WSR_IMAGE=build/b4b2_staged/pm7500.img tests/wss/wsr/run_wsr.sh pm7500
#
#  1. wssrsrc gen: the synthetic case files (build/wss_r/<machine>/cases/), fixed seed.
#  2. build_wsr.sh: the in-guest runner (build/wss_r/WSRRunner.bin), copied to build/wss_r/<machine>/.
#     The shared steps (cmake, build_wsr.sh, the copy) run under one flock on build/wss_r/.build.lock,
#     so several machines can be started together. WSR_SKIP_BUILD=1 skips cmake and build_wsr.sh and uses
#     the existing build/wss_r/WSRRunner.bin and host tools (build them once beforehand).
#  3. A copy of the machine's golden (Rule 15: the golden is only read) gets a root folder
#     ":WSR Cases:" holding the case files and the list (hfsutils, HOME in build/wss_r/<machine>/).
#  4. run_cst.py --runner build/wss_r/<machine>/WSRRunner.bin installs that runner on the copy in place
#     of the CST runner (build/cst/CSTRunner.bin is neither read nor written). run_cst.py ends
#     "VERDICT FAIL" because the CST's own IDs are absent; that line is expected and ignored.
#  5. wssrsrc verdict judges the run's cst_report.json: the WS-R verdict is the last line.
# Exit status: 0 PASS, 1 FAIL, 2 usage or setup error. The memory gate (free -m >= 3 GB, MemoryMax
# scope) is the caller's, as for any run_cst.py run; concurrent runs need their own emulator slots
# (tools/scripts/emu_slot.sh).
set -euo pipefail
cd "$(dirname "$0")/../../.."
machine="${1:-}"
case "$machine" in
  pm7500) golden=assets/disk-images/copland_b3_piedmont_256mb_pm7500.img ;;
  pmg3dt) golden=assets/disk-images/copland_b3_piedmont_256mb_gossamer.img ;;
  pm7100) golden=assets/disk-images/copland_b3_piedmont_256mb_pm7100.img ;;
  *) echo "usage: $0 <pm7500|pmg3dt|pm7100> [--exclude CASE]... | [--only CASE]... [run_cst.py args]" >&2; exit 2 ;;
esac
shift
excludes=()
while [ $# -gt 0 ] && { [ "$1" = "--exclude" ] || [ "$1" = "--only" ]; }; do
  [ $# -ge 2 ] || { echo "$0: $1 needs a case name" >&2; exit 2; }
  excludes+=("$1" "$2"); shift 2
done
if [ -n "${WSR_IMAGE:-}" ]; then
  [ -f "$WSR_IMAGE" ] || { echo "$0: WSR_IMAGE $WSR_IMAGE is missing" >&2; exit 2; }
  golden=$WSR_IMAGE
fi
[ -f "$golden" ] || { echo "$0: $golden is missing" >&2; exit 2; }

WSRSRC=build/Release/tools/host/wssrsrc
work=build/wss_r/$machine
mkdir -p build/wss_r
(
  # the shared build outputs (build/Release, build/wss_r/*.ppc.o, WSRRunner.pef/.bin) are written by
  # one run at a time; each machine then works from its own copy of the runner.
  # set -e does not work in here (the subshell is the left side of "||"), so every step says "|| exit":
  # a failed build must not leave an older runner to be tested
  exec 9>build/wss_r/.build.lock || exit
  flock 9 || exit
  if [ "${WSR_SKIP_BUILD:-}" = 1 ]; then
    [ -x "$WSRSRC" ] && [ -f build/wss_r/WSRRunner.bin ] || {
      echo "$0: WSR_SKIP_BUILD=1 but $WSRSRC or build/wss_r/WSRRunner.bin is missing" >&2; exit 2; }
  else
    cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release >/dev/null || exit
    cmake --build build/Release --target wssrsrc elf2pef mkcfmapp >/dev/null || exit
    bash tests/wss/wsr/build_wsr.sh || exit
  fi
  rm -rf "$work" || exit
  mkdir -p "$work/hh" || exit
  cp -p build/wss_r/WSRRunner.bin "$work/WSRRunner.bin"
) || exit 2
"$WSRSRC" gen "$work/cases" "${excludes[@]}"

src=$work/source.img
cp --reflink=auto "$golden" "$src"
chmod u+w "$src"
(
  export HOME=$PWD/$work/hh
  hmount "$src" 1 >/dev/null
  trap 'humount >/dev/null 2>&1 || true' EXIT
  hmkdir ":WSR Cases"
  for f in "$work"/cases/*.bin; do hcopy -m "$f" ":WSR Cases:"; done
  echo "WS-R: $(hls ":WSR Cases" | wc -l) files in :WSR Cases: on a copy of $(basename "$golden")"
)

trap 'rm -f "$src"' EXIT
stamp=$(date +%s)
# --only 1 2 3: a "CST Plan" naming WSR-01..03 (the runtime reads the two digits of each ID). It also
# keeps out the CST Fault Helper, whose deliberate 68K crash (CST-15) would count as unexpected here.
python3 tests/b3_stress_suite/run_cst.py --machine "$machine" --image "$src" --runner "$work/WSRRunner.bin" --no-firmware \
  --only 1 2 3 --timeout 900 "$@" 2>&1 | tee "$work/run_cst.log" || true
run_dir=$(sed -n 's/^.*run dir \(.*\)$/\1/p' "$work/run_cst.log" | tail -1)
[ -n "$run_dir" ] && [ -f "$run_dir/cst_report.json" ] || { echo "$0: no cst_report.json from this run" >&2; exit 2; }
[ "$(stat -c %Y "$run_dir/cst_report.json")" -ge "$stamp" ] || { echo "$0: stale report in $run_dir" >&2; exit 2; }
echo "== WS-R verdict ($machine, run $(basename "$run_dir"))"
"$WSRSRC" verdict "$work/cases/cases.tsv" "$run_dir/cst_report.json" | tee "$work/verdict.txt"
