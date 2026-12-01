#!/usr/bin/env bash
# lq68.sh LABEL COMPONENT...: launch via launch68.sh, then Command-Q and capture; montage both frames to shots/m_LABEL.png
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"; label=$1
"$T/launch68.sh" "${label}_a" "${@:2}" >/dev/null
"$T/k68.sh" meta_l-q; "$T/settle.sh" 60 2 >/dev/null; "$T/snap.sh" "${label}_b" >/dev/null
magick montage "shots/${label}_a.png" "shots/${label}_b.png" -tile 2x1 -geometry 480x360+2+2 "shots/m_${label}.png" && echo "shots/m_${label}.png"
