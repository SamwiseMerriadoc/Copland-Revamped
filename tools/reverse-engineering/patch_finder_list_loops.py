#!/usr/bin/env python3
"""
patch_finder_list_loops.py — Surgically patches all 7 Debug-only fLoops != 0 assertions
in Copland D11E4 Finder's List.cp compilation unit (TList::AssertNoLoops + 6 inline
List.cp dbgAssert guards) inside copland_b2_outer_banks.img -> copland_b2_outer_banks_listfix.img.

Every patch is a 4-byte in-place PowerPC instruction replacement inside Finder's PEF Code
Section 0 (zero size change, zero HFS catalog/extent change).
"""
import hashlib, shutil, struct
from pathlib import Path

ROOT = Path("/working_dir/c_ab79cfe3730618fc")
B2 = ROOT / "artifacts/copland_emu/b2_outer_banks"
SRC_IMG = B2 / "copland_b2_outer_banks.img"
DST_IMG = B2 / "copland_b2_outer_banks_listfix.img"

# Exact 24-byte context patterns (code_off, file_off_in_Finder, func_name, orig_24b, patch_rel_off, orig_word, new_word)
PATCHES = [
    (0x2418, 0x007e38, "TList::~TList (List.cp:194)",
     bytes.fromhex("801e001028000000418200143862571a388000c24bfff9a1"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq +0x14 -> b +0x14
    (0x2880, 0x0082a0, "TList::Insert (List.cp:319)",
     bytes.fromhex("801a001028000000418200147fe3fb783880013f4bfff539"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq +0x14 -> b +0x14
    (0x2b14, 0x008534, "TList::RemoveNoTrimNoUnregister (List.cp:403)",
     bytes.fromhex("801c001028000000418200147fe3fb78388001934bfff2a5"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq +0x14 -> b +0x14
    (0x2cb0, 0x0086d0, "TList::RemoveNoTrim (List.cp:426)",
     bytes.fromhex("801d001028000000418200147fe3fb78388001aa4bfff109"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq +0x14 -> b +0x14
    (0x34b0, 0x008ed0, "TList::AssertNoLoops ('List has loops')",
     bytes.fromhex("800300102800000041820010386257224bffe87d60000000"),
     8, bytes.fromhex("41820010"), bytes.fromhex("48000010")),  # beq +0x10 -> b +0x10
    (0x351c, 0x008f3c, "TList::Sort (List.cp:653)",
     bytes.fromhex("8019001028000000418200143862571a3880028d4bffe89d"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq +0x14 -> b +0x14
    (0x38fc, 0x00931c, "TObjectList::DeleteAllNoTrim (List.cp:918)",
     bytes.fromhex("801d001028000000418200143862571a388003964bffe4bd"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),  # beq +0x14 -> b +0x14
]

shutil.copyfile(SRC_IMG, DST_IMG)
img = bytearray(DST_IMG.read_bytes())

print(f"Patching {DST_IMG.name} ({len(img):,} B)...")
patched_sites = []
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
    patched_sites.append((name, code_off, file_off, disk_off, orig_w.hex(), new_w.hex()))
    print(f"  [OK] {name:<46s} code+0x{code_off:04x} disk+0x{disk_off:08x}: {orig_w.hex()} -> {new_w.hex()}")

DST_IMG.write_bytes(bytes(img))
sha = hashlib.sha256(bytes(img)).hexdigest()
print(f"\n[DONE] Wrote {DST_IMG.name}: {len(img):,} B, 7/7 sites patched (28 bytes changed), SHA-256={sha}")
