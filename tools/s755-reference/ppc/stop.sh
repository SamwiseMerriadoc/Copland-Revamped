#!/bin/sh
# stop.sh: DingusPPC ignores SIGTERM (enters its debugger), so force-kill the instance boot.sh started.
# boot.sh writes its PID to emu.pid in the work directory; only that process is killed (and only if it still is
# a dingusppc whose working directory is this one), never other dingusppc instances on the machine.
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); W=${S755_PPC_WORK:-$REPO/build/s755_reference}
cd "$W" || exit 1
W=$(pwd -P)
if [ ! -f emu.pid ]; then
    echo "stop.sh: no emu.pid in $W (boot.sh did not start an emulator here); nothing stopped" >&2
    exit 0
fi
p=$(cat emu.pid)
case $p in '' | *[!0-9]*) echo "stop.sh: bad emu.pid; nothing stopped" >&2; rm -f emu.pid; exit 1 ;; esac
if [ "$(cat "/proc/$p/comm" 2>/dev/null)" = dingusppc ] && [ "$(readlink "/proc/$p/cwd" 2>/dev/null)" = "$W" ]; then
    kill -9 "$p"
fi
rm -f emu.pid
