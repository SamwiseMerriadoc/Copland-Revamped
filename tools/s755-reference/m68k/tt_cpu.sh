#!/usr/bin/env bash
# tt_cpu.sh NAME: (Mac at the desktop) open :Test Programs:TattleTech 2.84f:TattleTech 2.84, show the CPUs section, snap
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"
"$T/mp68.py" 600 51 double && "$T/settle.sh" 30 1 && "$T/type68.py" "Test" && "$T/k68.sh" meta_l-o && "$T/settle.sh" 30 1 \
 && "$T/type68.py" "Tattle" && "$T/k68.sh" meta_l-o && "$T/settle.sh" 30 1 && "$T/type68.py" "TattleTech 2.84" && "$T/k68.sh" meta_l-o \
 && "$T/settle.sh" 180 4 && "$T/mp68.py" 322 97 down && "$T/mp68.py" 252 144 up && "$T/settle.sh" 30 1 && "$T/snap.sh" "$1"
