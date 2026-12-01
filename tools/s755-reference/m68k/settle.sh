#!/usr/bin/env bash
# settle.sh [max_s] [stable_polls]: wait until the framebuffer stops changing (N identical captures 3 s apart)
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"; max=${1:-90}; need=${2:-3}; n=0; prev=; t0=$SECONDS
until [ $n -ge $need ] || [ $((SECONDS - t0)) -ge $max ]; do
  sleep 3; rm -f .settle.ppm; "$T/qmon.py" "screendump $PWD/.settle.ppm" >/dev/null; sleep 0.3
  h=$(md5sum < .settle.ppm 2>/dev/null); if [ "$h" = "$prev" ]; then n=$((n+1)); else n=0; prev=$h; fi
done; echo "settled after $((SECONDS - t0)) s"
