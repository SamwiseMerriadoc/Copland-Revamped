#!/usr/bin/env bash
# key.sh KEY... : send keys to the emulator. "cmd+x" = Command-X (Alt_L with --swap-command-option).
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"
export DISPLAY=:45
wid=$(xdotool search --pid "$(pgrep -nx dingusppc)" --name DingusPPC 2>/dev/null | tail -1)
xdotool windowactivate --sync "$wid" 2>/dev/null; xdotool mousemove --window "$wid" 320 240
for k in "$@"; do
  if [[ "$k" == cmd+* ]]; then xdotool keydown Alt_L; sleep 0.1; xdotool key "${k#cmd+}"; sleep 0.1; xdotool keyup Alt_L
  else xdotool key "$k"; fi
  sleep 0.35
done
