#!/usr/bin/env bash
# k68.sh KEY...: send keys via the QEMU monitor (sendkey syntax: ret, tab, a, shift-a, meta_l-q = Command-Q, alt = Option)
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"; for k in "$@"; do "$T/qmon.py" "sendkey $k" >/dev/null; sleep 0.3; done
