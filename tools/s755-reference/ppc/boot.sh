#!/usr/bin/env bash
# boot.sh [extra dingusppc args...]: start the pm7500 reference machine (CD + reference disk) in the background
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"
if pgrep -x dingusppc >/dev/null || pgrep -x qemu-system-m68 >/dev/null; then echo "boot.sh: an emulator is already running; run stop.sh or shut the Mac down first" >&2; exit 1; fi
rm -f dingusppc.log
DISPLAY=:45 SDL_VIDEODRIVER=x11 WAYLAND_DISPLAY= nohup ${EMU:-$REPO/third_party/dingusppc/build/bin/dingusppc} -m pm7500 \
  -b "$REPO/assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM" -w . \
  --rambank1_size 128 --mon_id HiRes12-14in --swap-command-option -r "$@" > emu_stdout.log 2>&1 &
echo $! > emu.pid   # stop.sh stops exactly this process (nohup exec()s the emulator: same PID)
