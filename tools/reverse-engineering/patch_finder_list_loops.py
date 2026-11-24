#!/usr/bin/env python3
"""
patch_finder_list_loops.py — Surgically patches all 7 Debug-only fLoops != 0 assertions
in Copland D11E4 Finder's List.cp compilation unit (TList::AssertNoLoops + 6 inline
List.cp dbgAssert guards).

Every patch is a 4-byte in-place PowerPC instruction replacement inside Finder's PEF Code
Section 0 (zero size change, zero HFS catalog/extent change).
"""
import argparse
import hashlib
import shutil
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_B2 = REPO_ROOT.parent / "artifacts/copland_emu/b2_outer_banks"

PATCHES = [
    (0x2418, 0x007E38, "TList::~TList (List.cp:194)",
     bytes.fromhex("801e001028000000418200143862571a388000c24bfff9a1"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x2880, 0x0082A0, "TList::Insert (List.cp:319)",
     bytes.fromhex("801a001028000000418200147fe3fb783880013f4bfff539"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x2B14, 0x008534, "TList::RemoveNoTrimNoUnregister (List.cp:403)",
     bytes.fromhex("801c001028000000418200147fe3fb78388001934bfff2a5"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x2CB0, 0x0086D0, "TList::RemoveNoTrim (List.cp:426)",
     bytes.fromhex("801d001028000000418200147fe3fb78388001aa4bfff109"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x34B0, 0x008ED0, "TList::AssertNoLoops ('List has loops')",
     bytes.fromhex("800300102800000041820010386257224bffe87d60000000"),
     8, bytes.fromhex("41820010"), bytes.fromhex("48000010")),
    (0x351C, 0x008F3C, "TList::Sort (List.cp:653)",
     bytes.fromhex("8019001028000000418200143862571a3880028d4bffe89d"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
    (0x38FC, 0x00931C, "TObjectList::DeleteAllNoTrim (List.cp:918)",
     bytes.fromhex("801d001028000000418200143862571a388003964bffe4bd"),
     8, bytes.fromhex("41820014"), bytes.fromhex("48000014")),
]


def main() -> int:
    ap = argparse.ArgumentParser(description="Patch 7 List.cp Debug assertions in Copland Finder image.")
    ap.add_argument("--src", type=Path, default=DEFAULT_B2 / "copland_b2_outer_banks.img")
    ap.add_argument("--dst", type=Path, default=DEFAULT_B2 / "copland_b2_outer_banks_listfix.img")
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
        print(f"  [OK] {name:<46s} code+0x{code_off:04x} disk+0x{disk_off:08x}: {orig_w.hex()} -> {new_w.hex()}")

    args.dst.write_bytes(bytes(img))
    sha = hashlib.sha256(bytes(img)).hexdigest()
    print(f"\n[DONE] Wrote {args.dst.name}: {len(img):,} B, 7/7 sites patched (28 bytes changed), SHA-256={sha}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
