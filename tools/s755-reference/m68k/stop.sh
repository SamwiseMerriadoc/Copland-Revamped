#!/usr/bin/env bash
# stop.sh: hard-stop the 68K reference emulator (use only when the Mac is hung or already shut down)
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"
podman kill s755-ref68k 2>/dev/null; podman rm -f s755-ref68k >/dev/null 2>&1; pkill -9 -x qemu-system-m68; true
