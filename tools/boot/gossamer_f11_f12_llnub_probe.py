#!/usr/bin/env python3
"""
Non-destructive Beige G3 (pmg3dt) F-11/F-12 patcher & targeted LLNub Continue harness.

Rule 15 (Non-Destructive Image Policy): Always requires distinct src != dst paths
when applying experimental patches; never modifies the golden image in place.

Verified offsets in Copland D11E4 golden image:
  - F-11 (OFBooter PEF @ 0x1ca4480, readKeyMap +0x5378, disk offset 0x1ca99b8):
      Original: 39 00 00 04  (li r8, 4 -> sets BootKeyMap[1] bit 58 = Option key)
      Patched:  39 00 00 00  (li r8, 0 -> clean zero BootKeyMap when OF get-key-map fails on ttya)
  - F-12 (MeshDriver PEF @ 0x1c0c600, probe +0x2298, disk offset 0x1c0eef8):
      Original: 48 00 00 08  (b +0x22a0 -> DebugStr("MESH ID = 0x04, should be 0xE2 for CHRP"))
      Patched:  48 00 00 78  (b +0x2310 -> accept Heathrow MESH chip ID 0x04 cleanly)

Verified LLNub Continue protocol (NuKernel TLLNub::Continue @ code+0x30f8c):
  - Packet opcode: 105 (0x0069), dispatched via TLLNub vtable+0x5c (92(r5))
  - Format string: "L{LLD}W" (22 bytes big-endian: uint32, uint32, uint32, uint64, uint16)
  - Success reply: type=0x0000, body=0000 (noErr)
"""

import argparse
import os
import shutil
import struct
from pathlib import Path

PATCH_F11 = (0x1CA99B8, b"\x39\x00\x00\x04", b"\x39\x00\x00\x00", "OFBooter readKeyMap li r8,4 -> li r8,0")
PATCH_F12 = (0x1C0EEF8, b"\x48\x00\x00\x08", b"\x48\x00\x00\x78", "MeshDriver ID check b 0x22a0 -> b 0x2310")

LLNUB_CMD_CONTINUE = 105  # 0x0069 -> TLLNub::Continue__6TLLNubFv (vtable+0x5c)


def build_llnub_continue_payload(
    proc_id: int = 0,
    team_id: int = 0,
    task_id: int = 0,
    thread_id: int = 0,
    flags: int = 0,
) -> bytes:
    """Pack the 22-byte 'L{LLD}W' argument payload expected by Continue__6TLLNubFv."""
    return struct.pack(">IIIQH", proc_id, team_id, task_id, thread_id, flags)


def apply_patches_non_destructive(
    src: Path,
    dst: Path,
    patch_f11: bool = True,
    patch_f12: bool = False,
) -> list[str]:
    """Copy src -> dst (enforcing src != dst) and apply requested verified patches."""
    src_r = src.resolve()
    dst_r = dst.resolve()
    if src_r == dst_r:
        raise ValueError("Rule 15 violation: src and dst must be distinct paths")

    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src_r, dst_r)
    os.chmod(dst_r, 0o644)

    applied: list[str] = []
    patches = []
    if patch_f11:
        patches.append(PATCH_F11)
    if patch_f12:
        patches.append(PATCH_F12)

    with open(dst_r, "r+b") as fh:
        for offset, expected, replacement, label in patches:
            fh.seek(offset)
            cur = fh.read(len(expected))
            if cur != expected:
                raise ValueError(
                    f"Mismatch at {hex(offset)} ({label}): expected {expected.hex()}, found {cur.hex()}"
                )
            fh.seek(offset)
            fh.write(replacement)
            applied.append(f"{hex(offset)}: {expected.hex()} -> {replacement.hex()} ({label})")
    return applied


def main() -> int:
    ap = argparse.ArgumentParser(description="Non-destructive Beige G3 F-11/F-12 patcher")
    ap.add_argument("--src", required=True, type=Path, help="Read-only golden disk image")
    ap.add_argument("--dst", required=True, type=Path, help="Output scratch image path (must differ from --src)")
    ap.add_argument("--patch-f11", action="store_true", help="Apply F-11 OFBooter readKeyMap 0x1ca99b8 patch")
    ap.add_argument("--patch-f12", action="store_true", help="Apply F-12 MeshDriver Heathrow ID 0x1c0eef8 patch")
    args = ap.parse_args()

    applied = apply_patches_non_destructive(
        args.src,
        args.dst,
        patch_f11=args.patch_f11,
        patch_f12=args.patch_f12,
    )
    for line in applied:
        print(f"APPLIED: {line}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
