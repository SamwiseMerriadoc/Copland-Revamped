#!/usr/bin/env bash
# launchppc.sh LABEL COMPONENT...: Finder: close windows (Command-W x6), then type-select + Command-O each
# component (disk, folders, item) and capture shots/LABEL.png once the screen settles.
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"; label=$1; shift
"$T/key.sh" cmd+w cmd+w cmd+w cmd+w cmd+w cmd+w; "$T/settleppc.sh" 15 1 >/dev/null
for c in "$@"; do "$T/type.sh" "$c"; sleep 0.5; "$T/key.sh" cmd+o; "$T/settleppc.sh" 40 1 >/dev/null; done
"$T/settleppc.sh" 240 3 >/dev/null; "$T/shot.sh" "$label"
