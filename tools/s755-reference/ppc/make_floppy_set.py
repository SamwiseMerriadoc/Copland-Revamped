#!/usr/bin/env python3
"""make_floppy_set.py OUT.img FLOPPY.raw [FLOPPY.raw ...]

Build one SCSI disk image that presents several floppy volumes to System 7.5.5 at once, for old
installers that refuse to install from the disk they run on (e.g. Apple Installer 3.2) and that ask
for each floppy by volume name. Layout: the reference disk's Driver Descriptor Map, partition-map
entries 1-4 and driver/patch partitions (blocks 0..703, written by Apple Drive Setup 1.0.x), followed
by one Apple_HFS partition per floppy holding that floppy's raw HFS volume byte-for-byte.
"""
import os
import struct
import sys
from pathlib import Path

SECTOR = 512
HERE = Path(__file__).resolve().parent
REF = Path(os.environ.get("S755_PPC_WORK", Path(__file__).resolve().parents[3] / "build/s755_reference")) / "s755_reference_pristine_7.5.5.img"
FIRST_HFS = 704                                     # first block after the reference disk's drivers/patches


def main() -> int:
    out = Path(sys.argv[1])
    floppies = [Path(p) for p in sys.argv[2:]]
    head = bytearray(REF.open("rb").read(FIRST_HFS * SECTOR))
    if head[:2] != b"ER":
        raise SystemExit("reference disk has no DDM")
    tmpl = {i: bytes(head[SECTOR * i:SECTOR * (i + 1)]) for i in range(1, 6)}
    if tmpl[5][48:57] != b"Apple_HFS":
        raise SystemExit("unexpected reference partition map")
    nmap = 4 + len(floppies)
    img = bytearray(head)
    for i in range(1, 64):                          # clear the old map area, then rewrite entries
        img[SECTOR * i:SECTOR * (i + 1)] = bytes(SECTOR)
    for i in range(1, 5):
        e = bytearray(tmpl[i]); struct.pack_into(">I", e, 4, nmap); img[SECTOR * i:SECTOR * (i + 1)] = e
    start = FIRST_HFS
    for k, fl in enumerate(floppies):
        data = fl.read_bytes()
        if data[1024:1026] != b"BD":
            raise SystemExit(f"{fl}: no HFS MDB")
        name = data[1024 + 36 + 1:1024 + 36 + 1 + data[1024 + 36]]   # drVN (Pascal string)
        blocks = (len(data) + SECTOR - 1) // SECTOR
        e = bytearray(tmpl[5])
        struct.pack_into(">III", e, 4, nmap, start, blocks)
        e[16:48] = name.ljust(32, b"\0")
        struct.pack_into(">II", e, 80, 0, blocks)
        img[SECTOR * (5 + k):SECTOR * (6 + k)] = e
        img += data.ljust(blocks * SECTOR, b"\0")
        print(f"partition {5 + k}: {name.decode('mac_roman')} at {start}, {blocks} blocks")
        start += blocks
    struct.pack_into(">I", img, 4, len(img) // SECTOR)   # DDM sbBlkCount
    out.write_bytes(img)
    print(out, len(img))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
