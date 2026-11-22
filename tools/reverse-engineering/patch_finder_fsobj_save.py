#!/usr/bin/env python3
"""
patch_finder_fsobj_save.py — Surgically patches all 3 Debug-only dbgAssert("FSObject.cp", ...)
traps inside TFSObject::Save() (lines 2768, 2775, 2779) on top of copland_b2_outer_banks_listfix.img
to produce copland_b2_outer_banks_list_fsobj_fix.img.

Every patch is a 4-byte in-place PowerPC branch replacement (beq -> b, 12 bytes total)
inside Finder's PEF Code Section 0 (zero size change, zero HFS catalog/extent change).
"""
import hashlib, shutil
from pathlib import Path

ROOT = Path("/working_dir/c_ab79cfe3730618fc")
B2 = ROOT / "artifacts/copland_emu/b2_outer_banks"
SRC_IMG = B2 / "copland_b2_outer_banks_listfix.img"
DST_IMG = B2 / "copland_b2_outer_banks_list_fsobj_fix.img"

PATCHES = [
    (0x73fa0, 0x0799c0, "TFSObject::Save (FSObject.cp:2768)",
     bytes.fromhex("2c00ff84418200147fe3fb7838800ad04bf8de1d60000000"),
     4, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq 0x73fb8 -> b 0x73fb8
    (0x74018, 0x079a38, "TFSObject::Save (FSObject.cp:2775)",
     bytes.fromhex("2c00ff84418200147fe3fb7838800ad74bf8dda560000000"),
     4, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq 0x74030 -> b 0x74030
    (0x74040, 0x079a60, "TFSObject::Save (FSObject.cp:2779)",
     bytes.fromhex("2c000001418200147fe3fb7838800adb4bf8dd7d60000000"),
     4, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq 0x74058 -> b 0x74058
]

shutil.copyfile(SRC_IMG, DST_IMG)
img = bytearray(DST_IMG.read_bytes())

print(f"Patching {DST_IMG.name} ({len(img):,} B)...")
for code_off, file_off, name, pat, rel_off, orig_w, new_w in PATCHES:
    hits = []
    pos = 0
    while True:
        idx = img.find(pat, pos)
        if idx == -1:
            break
        hits.append(idx)
        pos = idx + 1
    assert len(hits) == 1, f"Expected exactly 1 match for {name}, found {len(hits)}: {hits}"
    disk_off = hits[0] + rel_off
    assert img[disk_off:disk_off+4] == orig_w
    img[disk_off:disk_off+4] = new_w
    print(f"  [OK] {name:<40s} code+0x{code_off+rel_off:05x} disk+0x{disk_off:08x}: {orig_w.hex()} -> {new_w.hex()}")

DST_IMG.write_bytes(bytes(img))
sha = hashlib.sha256(bytes(img)).hexdigest()
print(f"\n[DONE] Wrote {DST_IMG.name}: {len(img):,} B, 3/3 sites patched (12 bytes changed), SHA-256={sha}")
