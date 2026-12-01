#!/usr/bin/env bash
# settleppc.sh [max_s] [n]: wait until the DingusPPC window stops changing (n identical captures 3 s apart)
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"; max=${1:-90}; need=${2:-3}; n=0; prev=; t0=$SECONDS
until [ $n -ge $need ] || [ $((SECONDS - t0)) -ge $max ]; do
  sleep 3; "$T/shot.sh" _settle >/dev/null 2>&1; h=$(md5sum < shots/_settle.png 2>/dev/null)
  if [ "$h" = "$prev" ]; then n=$((n+1)); else n=0; prev=$h; fi
done; echo "settled after $((SECONDS - t0)) s"
