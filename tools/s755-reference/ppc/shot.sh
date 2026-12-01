#!/usr/bin/env bash
# shot.sh NAME [delay_s]: capture the DingusPPC window on :45 to shots/NAME.png
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"
export DISPLAY=:45
sleep "${2:-0}"
mkdir -p "shots"
wid=$(xdotool search --pid "$(pgrep -nx dingusppc)" --name DingusPPC 2>/dev/null | tail -1)
[ -z "$wid" ] && { echo "no window"; exit 1; }
timeout 20 import -window "$wid" "shots/$1.png" && echo "shots/$1.png wid=$wid"
