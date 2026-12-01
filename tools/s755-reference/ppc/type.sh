#!/usr/bin/env bash
# type.sh TEXT : type text slowly (Finder type-select, text fields)
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"
export DISPLAY=:45
wid=$(xdotool search --pid "$(pgrep -nx dingusppc)" --name DingusPPC 2>/dev/null | tail -1)
xdotool windowactivate --sync "$wid" 2>/dev/null; xdotool mousemove --window "$wid" 320 240
for ((i=0;i<${#1};i++)); do c="${1:i:1}"; [ "$c" = " " ] && c=space; xdotool key "$c"; sleep 0.15; done
