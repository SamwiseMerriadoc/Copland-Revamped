#!/usr/bin/env bash
# QuickTime check (2026-12-23): one machine. Does D11E4's QuickTime open, draw and play movies?
#
# usage: [QT_IMAGE=IMAGE] [QT_PREPARE_ONLY=1] tests/wss/qt/run_qt.sh <pm7500|pmg3dt|pm7100> [run_cst.py args]
#
#  QT_IMAGE (optional): the source image to copy in place of the golden, for a staged image before
#  promotion. It is only read.
#  QT_PREPARE_ONLY=1: build the movies, the runner and the test disk, then stop (no emulator); the disk
#  stays at build/wss_qt/<machine>/source.img.
#
#  1. qtmovies gen: our own movies and movies.txt, the table of what each must show.
#  2. build_qt.sh: the in-guest runner. The shared steps run under one flock on build/wss_qt/.build.lock,
#     so several machines can be started together. QT_SKIP_BUILD=1 uses the existing runner and tools.
#  3. A copy of the machine's golden (Rule 15) gets a root folder ":QT Movies:" (hfsutils, HOME in
#     build/wss_qt/<machine>/).
#  4. run_cst.py --runner installs the runner on the copy. Its own "VERDICT FAIL" is expected (the CST's
#     IDs are absent) and ignored.
#  5. qtmovies verdict judges the run's cst_report.json; the last line is the verdict.
# Exit status: 0 PASS, 1 FAIL, 2 usage or setup error. The memory gate and the emulator slot
# (tools/scripts/emu_slot.sh) are the caller's, as for any run_cst.py run.
set -Eeuo pipefail
trap 'exit 2' ERR # any failing setup step
cd "$(dirname "$0")/../../.."
machine="${1:-}"
case "$machine" in
  pm7500) golden=assets/disk-images/copland_b3_piedmont_256mb_pm7500.img ;;
  pmg3dt) golden=assets/disk-images/copland_b3_piedmont_256mb_gossamer.img ;;
  pm7100) golden=assets/disk-images/copland_b3_piedmont_256mb_pm7100.img ;;
  *) echo "usage: $0 <pm7500|pmg3dt|pm7100> [run_cst.py args]" >&2; exit 2 ;;
esac
shift
if [ -n "${QT_IMAGE:-}" ]; then golden=$QT_IMAGE; fi
[ -f "$golden" ] || { echo "$0: $golden is missing" >&2; exit 2; }

QTMOVIES=build/Release/tools/host/qtmovies
work=build/wss_qt/$machine
mkdir -p build/wss_qt
(
  exec 9>build/wss_qt/.build.lock
  flock 9
  if [ "${QT_SKIP_BUILD:-}" = 1 ]; then
    [ -x "$QTMOVIES" ] && [ -f build/wss_qt/QTRunner.bin ] || {
      echo "$0: QT_SKIP_BUILD=1 but $QTMOVIES or build/wss_qt/QTRunner.bin is missing" >&2; exit 2; }
  else
    cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build build/Release --target qtmovies elf2pef mkcfmapp >/dev/null
    bash tests/wss/qt/build_qt.sh
  fi
  rm -rf "$work"
  mkdir -p "$work/hh"
  cp -p build/wss_qt/QTRunner.bin "$work/QTRunner.bin"
)
"$QTMOVIES" gen "$work/movies"

src=$work/source.img
cp --reflink=auto "$golden" "$src"
chmod u+w "$src"
(
  export HOME=$PWD/$work/hh
  hmount "$src" 1 >/dev/null
  trap 'humount >/dev/null 2>&1 || true' EXIT
  hmkdir ":QT Movies"
  for f in "$work"/movies/*.mov; do
    name=":QT Movies:$(basename "$f")"
    hcopy -r "$f" "$name"
    hattrib -t MooV -c TVOD "$name"
  done
  hcopy -t "$work/movies/movies.txt" ":QT Movies:QT List"
  echo "QT: $(hls ":QT Movies" | wc -l) files in :QT Movies: on a copy of $(basename "$golden")"
)
if [ "${QT_PREPARE_ONLY:-}" = 1 ]; then
  echo "QT: prepared $src (runner $work/QTRunner.bin); not run"
  exit 0
fi

trap 'rm -f "$src"' EXIT
stamp=$(date +%s)
# --only 1 2 3 4: a "CST Plan" naming QTM-01..04 (the runtime reads the two digits of each ID). It also
# keeps out the CST Fault Helper, whose deliberate 68K crash (CST-15) would count as unexpected here.
python3 tests/b3_stress_suite/run_cst.py --machine "$machine" --image "$src" --runner "$work/QTRunner.bin" --no-firmware \
  --only 1 2 3 4 --timeout 300 "$@" 2>&1 | tee "$work/run_cst.log" || true
run_dir=$(sed -n 's/^.*run dir \(.*\)$/\1/p' "$work/run_cst.log" | tail -1)
[ -n "$run_dir" ] && [ -f "$run_dir/cst_report.json" ] || { echo "$0: no cst_report.json from this run" >&2; exit 2; }
[ "$(stat -c %Y "$run_dir/cst_report.json")" -ge "$stamp" ] || { echo "$0: stale report in $run_dir" >&2; exit 2; }
echo "== QuickTime verdict ($machine, run $(basename "$run_dir"))"
trap - ERR
rc=0
"$QTMOVIES" verdict "$work/movies/movies.txt" "$run_dir/cst_report.json" > "$work/verdict.txt" || rc=$?
cat "$work/verdict.txt"
exit "$rc"
