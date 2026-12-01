#!/usr/bin/env python3
"""hfs_thread_check.py IMG [START_BLOCK]: read-only HFS catalog check. Lists file/folder thread records
whose target file/folder record is missing (Disk First Aid: "Missing file record for file thread")."""
import struct, sys
img = open(sys.argv[1], "rb"); base = int(sys.argv[2]) * 512 if len(sys.argv) > 2 else 704 * 512
def rd(off, n): img.seek(base + off); return img.read(n)
mdb = rd(1024, 512); assert mdb[:2] == b"BD"
alblk = struct.unpack(">I", mdb[20:24])[0]; alst = struct.unpack(">H", mdb[28:30])[0]
ext = [struct.unpack(">HH", mdb[150 + 4 * i:154 + 4 * i]) for i in range(3)]   # drCTExtRec
def cat(off, n):   # read catalog file bytes at logical offset
    out = b""; pos = 0
    for st, cnt in ext:
        L = cnt * alblk
        if off < pos + L and n:
            s = off - pos; take = min(n, L - s)
            out += rd(alst * 512 + st * alblk + s, take); off += take; n -= take
        pos += L
    return out
hdr = cat(0, 512); nodesz = struct.unpack(">H", hdr[14 + 18:14 + 20])[0]
first_leaf = struct.unpack(">I", hdr[14 + 10:14 + 14])[0]
files, folders, fthreads, dthreads = {}, {}, [], []
node = first_leaf
while node:
    nd = cat(node * nodesz, nodesz); flink = struct.unpack(">I", nd[0:4])[0]; nrec = struct.unpack(">H", nd[10:12])[0]
    offs = [struct.unpack(">H", nd[nodesz - 2 * (i + 1):nodesz - 2 * i])[0] for i in range(nrec)]
    for o in offs:
        kl = nd[o]; par = struct.unpack(">I", nd[o + 2:o + 6])[0]; nm = nd[o + 7:o + 7 + nd[o + 6]]
        d = o + 1 + kl; d += d & 1; t = nd[d]
        if t == 1: folders[(par, nm)] = struct.unpack(">I", nd[d + 6:d + 10])[0]
        elif t == 2: files[(par, nm)] = struct.unpack(">I", nd[d + 20:d + 24])[0]
        elif t in (3, 4):
            tp = struct.unpack(">I", nd[d + 10:d + 14])[0]; tn = nd[d + 15:d + 15 + nd[d + 14]]
            (fthreads if t == 4 else dthreads).append((par, tp, tn))
    node = flink
bad = [(c, p, n) for c, p, n in fthreads if (p, n) not in files] + [(c, p, n) for c, p, n in dthreads if (p, n) not in folders]
print(f"{sys.argv[1]}: {len(files)} files, {len(folders)} folders, {len(fthreads)} file threads; orphan threads: {len(bad)}")
for c, p, n in bad: print(f"  thread CNID {c} -> parent {p} name {n.decode('mac_roman')!r}")
