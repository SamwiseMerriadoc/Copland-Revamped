#!/usr/bin/env python3
"""copy_hfs_tree.py SRC.img SRC_FOLDER DST.img DST_PARENT: copy an HFS folder tree (both forks + Finder
info, via MacBinary) from one disk image's first HFS partition to another's. Paths are Mac paths ending ':'
(e.g. ":Test Programs:ResEdit 2.1.3:" -> ":Test Programs:"). No emulator may be using either image."""
import os, subprocess, sys, tempfile
from pathlib import Path
W = Path(tempfile.mkdtemp(prefix="hfstree_")); ENV = dict(os.environ, HOME=str(W))
def hfs(*a):
    r = subprocess.run([x if isinstance(x, bytes) else str(x).encode() for x in a], env=ENV, capture_output=True)
    if r.returncode: raise RuntimeError(f"{a}: {r.stderr.decode(errors='replace')}")
    return r.stdout
src_img, src, dst_img, dst = sys.argv[1], sys.argv[2].encode("mac_roman"), sys.argv[3], sys.argv[4].encode("mac_roman")
items = []
hfs("hmount", src_img, "1")
def walk(d):
    for line in hfs("hls", "-a", "-1", "-F", d).split(b"\n"):
        if not line: continue
        isdir = line.endswith(b":"); nm = line[:-1] if (isdir or line.endswith(b"*")) else line
        p = d + nm
        if isdir: items.append((p + b":", None)); walk(p + b":")
        else:
            f = W / f"{len(items):05d}.bin"; hfs("hcopy", "-m", p, f); items.append((p, f))
top = src.rstrip(b":").rsplit(b":", 1)[-1]
walk(src); hfs("humount")
hfs("hmount", dst_img, "1"); hfs("hmkdir", dst + top)
for p, f in items:
    rel = p[len(src):]
    if f is None: hfs("hmkdir", dst + top + b":" + rel[:-1])
    else:
        parent = (dst + top + b":" + rel).rsplit(b":", 1)[0] + b":"; hfs("hcopy", "-m", f, parent)
hfs("humount")
print(f"{top.decode('mac_roman')}: {sum(1 for _, f in items if f)} files, {sum(1 for _, f in items if not f)} folders")
