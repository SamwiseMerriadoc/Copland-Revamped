#!/bin/sh
# Runner for the ADR-0009 Phase 3 differential test: 4 ops x 2 goldens,
# C driver vs Python reference driver, SHA-256 comparison per pair.
# Committed evidence (build/logs/): rebuilds the C driver from
# difftest_c_driver.c and runs difftest_py_driver.py with `python3 -I`.
# Usage: sh build/logs/difftest_run.sh [logfile]
#   default logfile: build/logs/difftest_rerun_<UTC timestamp>.log
# Requires: build/Release/tools/host/libcoplandhost.a (build it first:
#   cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release &&
#   cmake --build build/Release)
# Patched images -> build/difftest_scratch/ (disk-backed; ~4 GB, sequential).
# Exits 0 only if MATCHES=8 and every driver exited 0; writes EXIT=<n> last.
set -u
LOGDIR=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd) || exit 1
cd "$LOGDIR" || exit 1
S=build/difftest_scratch
LIB=build/Release/tools/host/libcoplandhost.a
mkdir -p "$S" || exit 1
if [ ! -f "$LIB" ]; then
    echo "MISSING $LIB — build it first (see header), then re-run." >&2
    echo "EXIT=1"
    exit 1
fi
OUT=${1:-}
if [ -z "$OUT" ]; then
    OUT=build/logs/difftest_rerun_$(date -u +%Y%m%d_%H%M%S).log
fi
: > "$OUT"
echo "RUNNER_START $(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$OUT"
echo "LIB=$LIB" >> "$OUT"
# Exact build line for the C driver (per the 13:06 review, point 2):
cc -std=c99 -O2 -Wall -Wextra -I tools/host/libcoplandhost/include \
   build/logs/difftest_c_driver.c "$LIB" -o "$S/difftest_c" >> "$OUT" 2>&1
BUILD_EXIT=$?
echo "BUILD_EXIT=$BUILD_EXIT" >> "$OUT"
if [ "$BUILD_EXIT" -ne 0 ]; then
    echo "RUN_DONE" >> "$OUT"
    echo "EXIT=1" >> "$OUT"
    exit 1
fi
GOLDENS="pm7500:assets/disk-images/copland_b3_piedmont_256mb_pm7500.img gossamer:assets/disk-images/copland_b3_piedmont_256mb_gossamer.img"
FAIL=0
for GENTRY in $GOLDENS; do
  TAG=${GENTRY%%:*}
  GPATH=${GENTRY#*:}
  for OP in 1 2 3 4; do
    COUT=$S/${TAG}_op${OP}_c.img
    PYOUT=$S/${TAG}_op${OP}_py.img
    echo "=== $TAG op$OP ===" >> "$OUT"
    "$S/difftest_c" "$GPATH" "$OP" "$COUT" >> "$OUT" 2>&1
    C_EXIT=$?
    echo "C_EXIT=$C_EXIT" >> "$OUT"
    python3 -I build/logs/difftest_py_driver.py "$GPATH" "$OP" "$PYOUT" >> "$OUT" 2>&1
    PY_EXIT=$?
    echo "PY_EXIT=$PY_EXIT" >> "$OUT"
    [ "$C_EXIT" -ne 0 ] && FAIL=1
    [ "$PY_EXIT" -ne 0 ] && FAIL=1
    if [ -f "$COUT" ] && [ -f "$PYOUT" ]; then
      CH=$(sha256sum "$COUT" | cut -d' ' -f1)
      PH=$(sha256sum "$PYOUT" | cut -d' ' -f1)
      echo "C_SHA256=$CH" >> "$OUT"
      echo "PY_SHA256=$PH" >> "$OUT"
      if [ "$CH" = "$PH" ]; then
        echo "MATCH=OK" >> "$OUT"
      else
        echo "MATCH=MISMATCH" >> "$OUT"
        cmp "$COUT" "$PYOUT" >> "$OUT" 2>&1 || true
        FAIL=1
      fi
    else
      echo "MATCH=NO_OUTPUT" >> "$OUT"
      FAIL=1
    fi
  done
done
echo "RUN_DONE" >> "$OUT"
MATCHES=$(grep -c "MATCH=OK" "$OUT")
echo "MATCHES=$MATCHES" >> "$OUT"
if [ "$MATCHES" -eq 8 ] && [ "$FAIL" -eq 0 ]; then
    echo "EXIT=0" >> "$OUT"
    exit 0
fi
echo "EXIT=1" >> "$OUT"
exit 1