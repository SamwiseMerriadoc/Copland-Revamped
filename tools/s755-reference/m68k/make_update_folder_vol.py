#!/usr/bin/env python3
"""make_update_folder_vol.py OUT.img FLOPPY.raw...  (env VOLNAME= volume name, SIZE_MB= size): build one HFS volume in Apple's CD/network install
layout -- the Installer + script from floppy 1 at the root, and one folder per floppy named exactly like
that floppy's volume, holding its full contents -- then wrap it as a bootable-driver SCSI disk."""
import os, subprocess, sys, tempfile
from pathlib import Path
HERE = Path(__file__).resolve().parent
W = Path(tempfile.mkdtemp(prefix="updvol_")); ENV = dict(os.environ, HOME=str(W))
def hfs(*a, check=True):
    r = subprocess.run([x if isinstance(x, bytes) else str(x).encode() for x in a], env=ENV, capture_output=True)
    if check and r.returncode: raise RuntimeError(f"{a}: {r.stderr.decode(errors='replace')}")
    return r.stdout
def export(raw):
    hfs("hmount", raw); name = hfs("hvol").split(b'"')[1]; items = []
    def walk(d):
        for line in hfs("hls", "-a", "-1", "-F", d).split(b"\n"):
            if not line: continue
            isdir = line.endswith(b":"); nm = line[:-1] if (isdir or line.endswith(b"*")) else line
            if d == b":" and nm in (b"Desktop DB", b"Desktop DF", b"Desktop"): continue
            p = d + nm
            if isdir: items.append((p + b":", None)); walk(p + b":")
            else:
                f = W / f"{len(list(W.iterdir()))}.bin"; hfs("hcopy", "-m", p, f); items.append((p, f))
    walk(b":"); hfs("humount"); return name, items
out = Path(sys.argv[1]); vol = W / "vol.raw"
size_mb = int(os.environ.get("SIZE_MB", 0)) or (sum(Path(r).stat().st_size for r in sys.argv[2:]) * 3 // (1 << 20) + 4)
with open(vol, "wb") as f: f.truncate(size_mb * 1024 * 1024)
hfs("hformat", "-l", os.environ.get("VOLNAME", "System 7.5.5 Update"), vol)
exports = [export(r) for r in sys.argv[2:]]
hfs("hmount", vol)
for k, (name, items) in enumerate(exports):
    base = b":" + name + b":"; hfs("hmkdir", base)
    for p, f in items:
        tgt = base + p[1:]
        if f is None: hfs("hmkdir", tgt[:-1])
        else:
            parent = tgt.rsplit(b":", 1)[0] + b":"; hfs("hcopy", "-m", f, parent)
            if k == 0 and p.count(b":") == 1: hfs("hcopy", "-m", f, b":")    # floppy-1 root items also at the volume root
    print(name.decode("mac_roman"), len(items), "items")
hfs("humount")
subprocess.run([sys.executable, str(HERE.parent / "ppc" / "make_floppy_set.py"), str(out), str(vol)], check=True)
