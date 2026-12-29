#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Build an end-user disk by the Power Patcher's own route, for every machine: its command line, the D11E4
# release as the only Apple input, this checkout's patch files and helper programs. The developer disks start
# from another image, so a patch step can accept theirs and refuse an end user's; this test sees that.
# Needs local files that are not in the repository; without one of them it is skipped and says which.
#   sh tests/integration/enduser_build.sh [build folder of the host tools, default build/Release]
# COPLAND_SOURCE: the release archive or unpacked folder. COPLAND_LIBHFS: libhfs with libhfs.a built.
# Exit status: 0 passed or skipped (77 when ENDUSER_SKIP_STATUS says so), 1 failed.
REPO=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
BUILD=${1:-$REPO/build/Release}
case $BUILD in /*) ;; *) BUILD=$REPO/$BUILD ;; esac

skip() {
    echo "*** enduser-build SKIPPED: $1 ***"
    exit "${ENDUSER_SKIP_STATUS:-0}"
}

SOURCE=${COPLAND_SOURCE:-}
if [ -z "$SOURCE" ]; then
    assets=$(readlink -f "$REPO/assets" 2>/dev/null)
    SOURCE="$assets/../../Apple Mac OS 8.0 (''Copland'' 8.0.D11E4)/Copland D11E4.sit"
fi
[ -e "$SOURCE" ] || skip "the D11E4 release is not here (set COPLAND_SOURCE)"
LIBHFS=${COPLAND_LIBHFS:-$REPO/build/patcher-proto/deps/hfsutils-3.2.6/libhfs}
[ -f "$LIBHFS/libhfs.a" ] || skip "libhfs is not built at $LIBHFS (make -C tools/power-patcher libhfs, or set COPLAND_LIBHFS)"
pkg-config --exists gio-2.0 2>/dev/null || skip "the gio-2.0 development files are not installed"
for tool in goldenpatch enduserpatch mkcfmapp; do
    [ -x "$BUILD/tools/host/$tool" ] || skip "$BUILD/tools/host/$tool is not built (make build)"
done

OUT=$REPO/build/enduser_check
rm -rf "$OUT"
mkdir -p "$OUT/home" || exit 1
if ! make -C "$REPO/tools/power-patcher" LIBHFS="$LIBHFS" power-patcher-cli >"$OUT/cli.log" 2>&1; then
    cat "$OUT/cli.log"
    echo "enduser-build: FAIL (the Power Patcher does not compile)"
    exit 1
fi

# one build per machine, side by side; nothing is fetched (no --fetch), nothing is written outside $OUT
build_one() {
    HOME=$OUT/home TMPDIR=$OUT/home "$REPO/tools/power-patcher/power-patcher-cli" --source "$SOURCE" \
        --files "$REPO" --tools "$BUILD/tools/host" --machine "$1" --ram "$2" --no-docs \
        --cache "$OUT/cache-$1" --out "$OUT/$1" >"$OUT/$1.log" 2>&1
}
build_one pm7500 128 & p1=$!
build_one pmg3dt 128 & p2=$!
build_one pm7100 136 & p3=$!
failed=0
for job in "pm7500:$p1" "pmg3dt:$p2" "pm7100:$p3"; do
    machine=${job%:*}
    if wait "${job#*:}"; then
        # a fresh disk must take every entry: a step that was left out with a warning fails here
        if grep "WARNING:" "$OUT/$machine.log"; then
            echo "enduser-build: FAIL for $machine, a warning in $OUT/$machine.log"
            failed=1
        fi
        echo "enduser-build: $machine built"
        rm -f "$OUT/$machine"/*.img
    else
        echo "enduser-build: FAIL for $machine, the end of $OUT/$machine.log:"
        tail -n 15 "$OUT/$machine.log"
        failed=1
    fi
done
exit "$failed"
