#!/usr/bin/env python3
"""
patch_finder_fsobj_save.py — Surgically patches all 3 Debug-only dbgAssert("FSObject.cp", ...)
traps inside TFSObject::Save() (lines 2768, 2775, 2779).

Every patch is a 4-byte in-place PowerPC branch replacement (beq -> b, 12 bytes total)
inside Finder's PEF Code Section 0 (zero size change, zero HFS catalog/extent change).
"""
import argparse
import hashlib
import shutil
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_B2 = REPO_ROOT.parent / "artifacts/copland_emu/b2_outer_banks"

PATCHES = [
    (0x73FA0, 0x0799C0, "TFSObject::Save (FSObject.cp:2768)",
     bytes.fromhex("2c00ff84418200147fe3fb7838800ad04bf8de1d60000000"),
     4, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x74018, 0x079A38, "TFSObject::Save (FSObject.cp:2775)",
     bytes.fromhex("2c00ff84418200147fe3fb7838800ad74bf8dda560000000"),
     4, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x74040, 0x079A60, "TFSObject::Save (FSObject.cp:2779)",
     bytes.fromhex("2c000001418200147fe3fb7838800adb4bf8dd7d60000000"),
     4, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
]


def main() -> int:
    ap = argparse.ArgumentParser(description="Patch 3 FSObject.cp Debug assertions in Copland Finder image.")
    ap.add_argument("--src", type=Path, default=DEFAULT_B2 / "copland_b2_outer_banks_listfix.img")
    ap.add_argument("--dst", type=Path, default=DEFAULT_B2 / "copland_b2_outer_banks_list_fsobj_fix.img")
    args = ap.parse_args()

    if args.src.resolve() == args.dst.resolve():
        raise ValueError("Refusing src == dst destructive patch (Rule 15)")

    shutil.copyfile(args.src, args.dst)
    img = bytearray(args.dst.read_bytes())

    print(f"Patching {args.dst.name} ({len(img):,} B)...")
    for code_off, _file_off, name, pat, rel_off, orig_w, new_w in PATCHES:
        hits = []
        pos = 0
        while True:
            idx = img.find(pat, pos)
            if idx == -1:
                break
            hits.append(idx)
            pos = idx + 1
        if len(hits) != 1:
            raise RuntimeError(f"Expected exactly 1 match for {name}, found {len(hits)}: {hits}")
        disk_off = hits[0] + rel_off
        if img[disk_off : disk_off + 4] != orig_w:
            raise RuntimeError(f"Unexpected original opcode at 0x{disk_off:08x} for {name}")
        img[disk_off : disk_off + 4] = new_w
        print(f"  [OK] {name:<40s} code+0x{code_off+rel_off:05x} disk+0x{disk_off:08x}: {orig_w.hex()} -> {new_w.hex()}")

    args.dst.write_bytes(bytes(img))
    sha = hashlib.sha256(bytes(img)).hexdigest()
    print(f"\n[DONE] Wrote {args.dst.name}: {len(img):,} B, 3/3 sites patched (12 bytes changed), SHA-256={sha}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
