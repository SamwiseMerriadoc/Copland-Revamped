#!/usr/bin/env python3
"""
patch_finder_copy_resolve.py — Surgically patches Debug-only dbgAssert("Copy.cp", 1463)
inside TCopy::ResolveDiskSpace() on top of copland_b2_outer_banks_list_fsobj_fix.img
to produce copland_b2_outer_banks_list_fsobj_copy_fix.img.

Patch: 4-byte in-place PowerPC branch replacement (bne 0x0b5718 -> b 0x0b5718)
at code+0x0b5704 (40820014 -> 48000014) inside Finder PEF Code Section 0.
"""
import hashlib, shutil
from pathlib import Path

ROOT = Path("/working_dir/c_ab79cfe3730618fc")
B2 = ROOT / "artifacts/copland_emu/b2_outer_banks"
SRC_IMG = B2 / "copland_b2_outer_banks_list_fsobj_fix.img"
DST_IMG = B2 / "copland_b2_outer_banks_list_fsobj_copy_fix.img"

# 0x0b5700: cmplwi r23, 0x0 | 0x0b5704: bne 0x0b5718 | 0x0b5708: mr r3, r28 | 0x0b570c: li r4, 1463 | 0x0b5710: bl 0x1dcc
PAT = bytes.fromhex("28170000408200147f83e378388005b74bf4c6bd")
REL_OFF = 4
ORIG_W = bytes.fromhex("40820014")
NEW_W  = bytes.fromhex("48000014")

shutil.copyfile(SRC_IMG, DST_IMG)
img = bytearray(DST_IMG.read_bytes())

hits = []
pos = 0
while True:
    idx = img.find(PAT, pos)
    if idx == -1:
        break
    hits.append(idx)
    pos = idx + 1

assert len(hits) == 1, f"Expected exactly 1 match for Copy.cp:1463, found {len(hits)}: {hits}"
disk_off = hits[0] + REL_OFF
assert img[disk_off:disk_off + 4] == ORIG_W
img[disk_off:disk_off + 4] = NEW_W

DST_IMG.write_bytes(bytes(img))
sha = hashlib.sha256(bytes(img)).hexdigest()
print(f"[OK] TCopy::ResolveDiskSpace (Copy.cp:1463) code+0x0b5704 disk+0x{disk_off:08x}: {ORIG_W.hex()} -> {NEW_W.hex()}")
print(f"[DONE] Wrote {DST_IMG.name}: {len(img):,} B, SHA-256={sha}")
