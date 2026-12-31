#!/bin/sh
# check_pascal_lengths.sh [ROOT] -- every Pascal string literal of the form "\xNN" "text" in the network, panel and start-up sources has a length byte that equals the text length.
# (net43bk, round 35: "\x0e" "CNetStatusStart" is 15 characters; FindSymbol looked for a name that does not exist, so the library looked unusable.)
set -eu
root=${1:-.}
python3 -I - "$root" <<'PY'
import re, sys, glob
root = sys.argv[1]
files = glob.glob(root + "/source/copland/net/**/*.[ch]", recursive=True) + glob.glob(root + "/source/copland/system/tcpip_*.h") + glob.glob(root + "/source/copland/system/control_panels_startup.c")
bad = 0; n = 0
for f in files:
    for ln, line in enumerate(open(f, errors="replace"), 1):
        for m in re.finditer(r'"\\x([0-9a-fA-F]{2})"\s*"([^"\\]*)"', line):
            n += 1
            if int(m.group(1), 16) != len(m.group(2)):
                bad += 1; print("FAIL  %s:%d: length byte 0x%s = %d but \"%s\" has %d characters" % (f, ln, m.group(1), int(m.group(1), 16), m.group(2), len(m.group(2))))
print("%s  Pascal string literals: %d checked, %d wrong" % ("PASS" if not bad else "FAIL", n, bad))
sys.exit(1 if bad else 0)
PY
