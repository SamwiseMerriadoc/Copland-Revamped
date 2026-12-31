#!/bin/sh
# check_path_colon.sh [ROOT | --self-test] -- every path constant (#define ..._PATH "...") of the network, panel, start-up and USB test sources that contains a colon
# starts with a colon.  On the Mac a name with a colon inside and none in front is a FULL path: its first part is the NAME OF THE VOLUME.
# (net48 run, 2026-12-26: HOLDER_DISK_PATH "Mac OS Folder:System Libraries:QuickDraw3D" took "Mac OS Folder" for a volume: FSMakeFSSpec -35.)
set -eu
check() {
python3 -I - "$1" <<'PY'
import re, sys, glob
root = sys.argv[1]
files = (glob.glob(root + "/source/copland/net/**/*.[ch]", recursive=True) + glob.glob(root + "/source/copland/system/tcpip_*.h")
         + glob.glob(root + "/source/copland/system/control_panels_startup.c") + glob.glob(root + "/source/copland/drivers/usb/*.c"))
bad = 0; n = 0
for f in files:
    for ln, line in enumerate(open(f, errors="replace"), 1):
        m = re.match(r'\s*#\s*define\s+\w*PATH\w*\s+"([^"]*)"', line)
        if m and ":" in m.group(1):
            n += 1
            if not m.group(1).startswith(":"):
                bad += 1; print("FAIL  %s:%d: path \"%s\" has a colon inside and none in front (a full path: its first part is a volume name)" % (f, ln, m.group(1)))
print("%s  path constants with a colon: %d checked, %d without the leading colon" % ("PASS" if not bad else "FAIL", n, bad))
sys.exit(1 if bad else 0)
PY
}
if [ "${1:-}" = "--self-test" ]; then
    d=$(mktemp -d); mkdir -p "$d/source/copland/net/otmod"
    printf '#define HOLDER_DISK_PATH "Mac OS Folder:A:B"\n' > "$d/source/copland/net/otmod/x.c"
    if check "$d" >/dev/null 2>&1; then echo "FAIL  self-test: a path without the leading colon was accepted"; rm -rf "$d"; exit 1; fi
    printf '#define HOLDER_DISK_PATH ":Mac OS Folder:A:B"\n' > "$d/source/copland/net/otmod/x.c"
    check "$d" >/dev/null || { echo "FAIL  self-test: a good path was refused"; rm -rf "$d"; exit 1; }
    rm -rf "$d"; echo "PASS  self-test"; exit 0
fi
check "${1:-.}"
