#!/usr/bin/env python3
"""
Non-destructive Beige G3 (pmg3dt) F-11/F-12/F-13A/F-13B patcher & LLNub Continue helper.

Rule 15 (Non-Destructive Image Policy): Always requires distinct src != dst paths
when applying experimental patches; never modifies the golden image in place.

Verified offsets in Copland D11E4 golden image:
  - F-11 (OFBooter PEF @ 0x1ca4480, readKeyMap +0x5378, disk offset 0x1ca99b8):
      Original: 39 00 00 04  (li r8, 4 -> sets BootKeyMap[1] bit 58 = Option key)
      Patched:  39 00 00 00  (li r8, 0 -> clean zero BootKeyMap when OF get-key-map fails on ttya)
  - F-12 (MeshDriver PEF @ 0x1c0c600, probe +0x2298, disk offset 0x1c0eef8):
      Original: 48 00 00 08  (b +0x22a0 -> DebugStr("MESH ID = 0x04, should be 0xE2 for CHRP"))
      Patched:  48 00 00 78  (b +0x2310 -> accept Heathrow MESH chip ID 0x04 cleanly)
  - F-13A (SCSI Family PEF @ 0x1c32600, FindAndInitializeDriver +0x55b8, disk offset 0x1c38508):
      Original: 40 81 00 24  (ble 0x55dc -> calls DFMRemovePlugIns when count > 1 -> DefaultAllocator.c:423)
      Patched:  48 00 00 24  (b 0x55dc   -> skip buggy DFMRemovePlugIns free path after DFMReportInitStatus('scsi', 0))
  - F-13B (BanditDriver PEF @ 0x1bd3600, PCIPluginInitDeviceEntry -> Grackle MPC106 Mechanism #1):
      0x1bd4a20 (+0x0f00): 80 a1 00 3c -> 48 00 06 f4  (b +0x15f4 -> route Type 0 through unified Mech #1 builder)
      0x1bd5138 (+0x1618): 60 a5 00 01 -> 64 a5 80 00  (oris r5, r5, 0x8000 -> set Grackle Config Enable bit 31)
      0x1bd5188 (+0x1668): 65 29 00 80 -> 3d 29 0c c0  (addis r9, r9, 0x0CC0 -> Config Addr 0xF2000000+0x0CC00000=0xFEC00000)
      0x1bd51a4 (+0x1684): 65 8c 00 c0 -> 3d 8c 0c e0  (addis r12, r12, 0x0CE0 -> Config Data 0xF2000000+0x0CE00000=0xFEE00000)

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
PATCH_F13A = (0x1C38508, b"\x40\x81\x00\x24", b"\x48\x00\x00\x24", "SCSI Family FindAndInitializeDriver ble 0x55dc -> b 0x55dc")
PATCH_F15A = (0x1BFCDDC, b"\x38\x81\x00\x68", b"\x38\x81\x00\x50", "PSMotherboard mesh IST r1+104 -> r1+80 (Heathrow IRQ 0x0C + DMA 0x00)")
PATCHES_F13B = [
    (0x1BD4A20, b"\x80\xa1\x00\x3c", b"\x48\x00\x06\xf4", "BanditDriver Type 0 -> unified Mech #1 (b +0x15f4)"),
    (0x1BD5138, b"\x60\xa5\x00\x01", b"\x64\xa5\x80\x00", "BanditDriver Mech #1 Enable bit (oris r5,r5,0x8000)"),
    (0x1BD5188, b"\x65\x29\x00\x80", b"\x3d\x29\x0c\xc0", "BanditDriver CfgAddr +0x0CC00000 (0xFEC00000)"),
    (0x1BD51A4, b"\x65\x8c\x00\xc0", b"\x3d\x8c\x0c\xe0", "BanditDriver CfgData +0x0CE00000 (0xFEE00000)"),
]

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
    patch_f13a: bool = False,
    patch_f13b: bool = False,
    patch_f15a: bool = False,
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
    if patch_f13a:
        patches.append(PATCH_F13A)
    if patch_f13b:
        patches.extend(PATCHES_F13B)
    if patch_f15a:
        patches.append(PATCH_F15A)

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
    ap = argparse.ArgumentParser(description="Non-destructive Beige G3 F-11/F-12/F-13A/F-13B patcher")
    ap.add_argument("--src", required=True, type=Path, help="Read-only golden disk image")
    ap.add_argument("--dst", required=True, type=Path, help="Output scratch image path (must differ from --src)")
    ap.add_argument("--patch-f11", action="store_true", help="Apply F-11 OFBooter readKeyMap 0x1ca99b8 patch")
    ap.add_argument("--patch-f12", action="store_true", help="Apply F-12 MeshDriver Heathrow ID 0x1c0eef8 patch")
    ap.add_argument("--patch-f13a", action="store_true", help="Apply F-13A SCSI Family DFMRemovePlugIns 0x1c38508 patch")
    ap.add_argument("--patch-f13b", action="store_true", help="Apply F-13B BanditDriver -> Grackle MPC106 Mech #1 patches")
    ap.add_argument("--patch-f15a", action="store_true", help="Apply F-15A PSMotherboard mesh IST Heathrow IRQ 0x0C/DMA 0x00 patch")
    args = ap.parse_args()

    applied = apply_patches_non_destructive(
        args.src,
        args.dst,
        patch_f11=args.patch_f11,
        patch_f12=args.patch_f12,
        patch_f13a=args.patch_f13a,
        patch_f13b=args.patch_f13b,
        patch_f15a=args.patch_f15a,
    )
    for line in applied:
        print(f"APPLIED: {line}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
