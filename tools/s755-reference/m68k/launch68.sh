#!/usr/bin/env bash
# launch68.sh LABEL COMPONENT... : from the Finder, close all windows, then type-select + Command-O each
# component in turn (disk, folders, item) and capture shots/LABEL.png once the screen settles.
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"; label=$1; shift
"$T/k68.sh" meta_l-alt-w; "$T/settle.sh" 15 1 >/dev/null
for c in "$@"; do "$T/type68.py" "$c"; sleep 0.5; "$T/k68.sh" meta_l-o; "$T/settle.sh" 30 1 >/dev/null; done
"$T/settle.sh" 240 4 >/dev/null; "$T/snap.sh" "$label"
