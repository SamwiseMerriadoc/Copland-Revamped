#!/usr/bin/env bash
# stop.sh: DingusPPC ignores SIGTERM (enters its debugger), so force-kill every instance.
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_PPC_WORK:-$REPO/build/s755_reference}"
for p in $(pgrep -x dingusppc); do kill -9 "$p"; done
