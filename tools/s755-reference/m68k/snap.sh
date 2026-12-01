#!/usr/bin/env bash
# snap.sh NAME: framebuffer capture via the QEMU monitor -> shots/NAME.png
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"; rm -f .snap.ppm; "$T/qmon.py" "screendump $PWD/.snap.ppm" >/dev/null
for i in $(seq 40); do [ -s .snap.ppm ] && break; sleep 0.05; done; sleep 0.1
magick .snap.ppm "shots/$1.png" && echo "shots/$1.png"
