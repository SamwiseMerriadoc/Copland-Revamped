#!/usr/bin/env python3
"""
Non-destructive Beige G3 (pmg3dt) F-11..F-21 patcher & LLNub Continue helper.

Rule 15 (Non-Destructive Image Policy): Always requires distinct src != dst paths
when applying experimental patches; never modifies the golden image in place.

Verified targets:
  - b2     : Copland D11E4 legacy image offsets
  - winref : copland_b2_outer_banks_winref_fix.img (Beta B2 Outer Banks FINAL)
  - 1gb    : copland_b2_1gb_tester.img (1 GB test disk image)

Key new Gossamer fixes:
  - F-20 (Emulated68KContext Init68KEmulator lookup):
      68k opcode 0xFE0E -> ROM dcbf helper +16 -> +40 (0x38c60010 -> 0x38c60028)
      for Nov 1997 Beige G3 ROM 79D68D63 (Init68KEmulator at ROM 0x36DAA4).
  - F-21 (PSMotherboard::updateDeviceTree optional /platinum):
      38600001 (li r3, 1 error abort) -> 48000030 (b +0x30 dispose & continue)
      so missing /platinum skips cleanly like sixty6 without ATI MainScreen theft.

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

PatchSpec = tuple[int, bytes, bytes, str]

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

TARGET_PATCH_TABLES: dict[str, dict[str, list[PatchSpec]]] = {
    "b2": {
        "f11": [PATCH_F11],
        "f12": [PATCH_F12],
        "f13a": [PATCH_F13A],
        "f13b": list(PATCHES_F13B),
        "f15a": [PATCH_F15A],
    },
    "winref": {
        "f11": [(0x03EC7B8, b"\x39\x00\x00\x04", b"\x39\x00\x00\x00", "F-11 OFBooter readKeyMap li r8,4 -> li r8,0")],
        "f12": [(0x2265CF8, b"\x48\x00\x00\x08", b"\x48\x00\x00\x78", "F-12 MeshDriver ID check b 0x22a0 -> b 0x2310")],
        "f13a": [(0x228CB08, b"\x40\x81\x00\x24", b"\x48\x00\x00\x24", "F-13A SCSI Family DFMRemovePlugIns ble -> b")],
        "f13b": [
            (0x2235020, b"\x80\xa1\x00\x3c", b"\x48\x00\x06\xf4", "F-13B BanditDriver Type 0 -> unified Mech #1"),
            (0x2235738, b"\x60\xa5\x00\x01", b"\x64\xa5\x80\x00", "F-13B BanditDriver Mech #1 Enable bit"),
            (0x2235788, b"\x65\x29\x00\x80", b"\x3d\x29\x0c\xc0", "F-13B BanditDriver CfgAddr -> 0xFEC00000"),
            (0x22357A4, b"\x65\x8c\x00\xc0", b"\x3d\x8c\x0c\xe0", "F-13B BanditDriver CfgData -> 0xFEE00000"),
        ],
        "f15a": [(0x224EBDC, b"\x38\x81\x00\x68", b"\x38\x81\x00\x50", "F-15A PSMotherboard mesh IST Heathrow IRQ 0x0C")],
        "f20": [(0x1FDD03C, b"\x38\xc6\x00\x10", b"\x38\xc6\x00\x28", "F-20 Emulated68KContext Init68KEmulator +16 -> +40")],
        "f21": [(0x2250A98, b"\x38\x60\x00\x01", b"\x48\x00\x00\x30", "F-21 PSMotherboard optional /platinum (skip when absent)")],
        # F-22 ported to the winref layout (F-25, 2026-12-06). PSMotherboard (33,650 B) is the same PEF
        # as in the 1gb image; both sites sit at the 1gb offsets + 0x81BC00 here.
        "f22": [
            (0x224F184, b"\x38\x60\x00\x00", b"\x48\x00\x19\x18", "F-22 PSMotherboard initializeInterruptTree exit -> DBAT3 trampoline"),
            (
                0x2250A9C,
                bytes.fromhex("480006143861006c8081007c80a100804bffef1d90610084808100842c0400004182000c80610084"),
                bytes.fromhex("3c60f3006063002a7c7f83a68062ffd880630008606300077c7e83a64c00012c386000004bffe6c8"),
                "F-22 PSMotherboard DBAT3 gGrandCentralBase pinning trampoline",
            ),
        ],
    },
    "1gb": {
        "f11": [(0x0408BB8, b"\x39\x00\x00\x04", b"\x39\x00\x00\x00", "F-11 OFBooter readKeyMap li r8,4 -> li r8,0")],
        "f12": [(0x1A5D0F8, b"\x48\x00\x00\x08", b"\x48\x00\x00\x78", "F-12 MeshDriver ID check b 0x22a0 -> b 0x2310")],
        "f13a": [(0x1A90708, b"\x40\x81\x00\x24", b"\x48\x00\x00\x24", "F-13A SCSI Family DFMRemovePlugIns ble -> b")],
        "f13b": [
            (0x19D3C20, b"\x80\xa1\x00\x3c", b"\x48\x00\x06\xf4", "F-13B BanditDriver Type 0 -> unified Mech #1 (copy 1)"),
            (0x19D4338, b"\x60\xa5\x00\x01", b"\x64\xa5\x80\x00", "F-13B BanditDriver Mech #1 Enable bit (copy 1)"),
            (0x19D4388, b"\x65\x29\x00\x80", b"\x3d\x29\x0c\xc0", "F-13B BanditDriver CfgAddr -> 0xFEC00000 (copy 1)"),
            (0x19D43A4, b"\x65\x8c\x00\xc0", b"\x3d\x8c\x0c\xe0", "F-13B BanditDriver CfgData -> 0xFEE00000 (copy 1)"),
            (0x19E3C20, b"\x80\xa1\x00\x3c", b"\x48\x00\x06\xf4", "F-13B BanditDriver Type 0 -> unified Mech #1 (copy 2)"),
            (0x19E4338, b"\x60\xa5\x00\x01", b"\x64\xa5\x80\x00", "F-13B BanditDriver Mech #1 Enable bit (copy 2)"),
            (0x19E4388, b"\x65\x29\x00\x80", b"\x3d\x29\x0c\xc0", "F-13B BanditDriver CfgAddr -> 0xFEC00000 (copy 2)"),
            (0x19E43A4, b"\x65\x8c\x00\xc0", b"\x3d\x8c\x0c\xe0", "F-13B BanditDriver CfgData -> 0xFEE00000 (copy 2)"),
        ],
        "f15a": [(0x1A32FDC, b"\x38\x81\x00\x68", b"\x38\x81\x00\x50", "F-15A PSMotherboard mesh IST Heathrow IRQ 0x0C")],
        "f20": [(0x3B82C3C, b"\x38\xc6\x00\x10", b"\x38\xc6\x00\x28", "F-20 Emulated68KContext Init68KEmulator +16 -> +40")],
        "f21": [(0x1A34E98, b"\x38\x60\x00\x01", b"\x48\x00\x00\x30", "F-21 PSMotherboard optional /platinum (skip when absent)")],
        "f22": [
            (0x1A33584, b"\x38\x60\x00\x00", b"\x48\x00\x19\x18", "F-22 PSMotherboard initializeInterruptTree exit -> DBAT3 trampoline"),
            (
                0x1A34E9C,
                bytes.fromhex("480006143861006c8081007c80a100804bffef1d90610084808100842c0400004182000c80610084"),
                bytes.fromhex("3c60f3006063002a7c7f83a68062ffd880630008606300077c7e83a64c00012c386000004bffe6c8"),
                "F-22 PSMotherboard DBAT3 gGrandCentralBase pinning trampoline",
            ),
        ],
        "ram256": [
            (0x028AA830, b"\x00\x10\x00\x08", b"\x00\x40\x00\x08", "256MB MemAllocatorGlobals totalSize 1MB -> 4MB"),
            (0x028AA938, b"\x00\x4D\x00\x0C", b"\x00\x4D\x00\x30", "256MB MemAllocatorGlobals pool0 size 256KB -> 1MB"),
            (0x028AA944, b"\x00\x08\x00\x08", b"\x00\x20\x00\x08", "256MB MemAllocatorGlobals pool1 offset/size 256KB -> 1MB"),
            (0x028AA94C, b"\x00\x1D\x00\x04", b"\x00\x1D\x00\x10", "256MB MemAllocatorGlobals pool2 size 256KB -> 1MB"),
            (0x028B79AC, b"\x3C\xC0\x00\x04", b"\x3C\xC0\x00\x10", "256MB MemAllocators lis r6, 4 -> lis r6, 16"),
            (0x028B79CC, b"\x3D\x40\x00\x04", b"\x3D\x40\x00\x10", "256MB MemAllocators lis r10, 4 -> lis r10, 16"),
            (0x028B7A68, b"\x3C\xE0\x00\x04", b"\x3C\xE0\x00\x10", "256MB MemAllocators lis r7, 4 -> lis r7, 16"),
            (0x028B7A88, b"\x3D\x60\x00\x04", b"\x3D\x60\x00\x10", "256MB MemAllocators lis r11, 4 -> lis r11, 16"),
        ],
    },
}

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
    patch_f20: bool = False,
    patch_f21: bool = False,
    patch_f22: bool = False,
    patch_ram256: bool = False,
    target: str = "b2",
) -> list[str]:
    """Copy src -> dst (enforcing src != dst) and apply requested verified patches."""
    if target not in TARGET_PATCH_TABLES:
        raise ValueError(f"Unknown target {target!r}; expected one of {sorted(TARGET_PATCH_TABLES)}")

    src_r = src.resolve()
    dst_r = dst.resolve()
    if src_r == dst_r:
        raise ValueError("Rule 15 violation: src and dst must be distinct paths")

    table = TARGET_PATCH_TABLES[target]
    selected = [
        ("f11", patch_f11),
        ("f12", patch_f12),
        ("f13a", patch_f13a),
        ("f13b", patch_f13b),
        ("f15a", patch_f15a),
        ("f20", patch_f20),
        ("f21", patch_f21),
        ("f22", patch_f22),
        ("ram256", patch_ram256),
    ]
    patches: list[PatchSpec] = []
    for key, enabled in selected:
        if not enabled:
            continue
        if key not in table:
            raise ValueError(f"Patch {key!r} is not defined for target {target!r}")
        patches.extend(table[key])

    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src_r, dst_r)
    os.chmod(dst_r, 0o644)

    applied: list[str] = []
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
    ap = argparse.ArgumentParser(description="Non-destructive Beige G3 F-11..F-22 + 256MB RAM patcher")
    ap.add_argument("--src", required=True, type=Path, help="Read-only golden disk image")
    ap.add_argument("--dst", required=True, type=Path, help="Output scratch image path (must differ from --src)")
    ap.add_argument("--target", default="b2", choices=sorted(TARGET_PATCH_TABLES), help="Disk image offset table (default: b2)")
    ap.add_argument("--patch-f11", action="store_true", help="Apply F-11 OFBooter readKeyMap patch")
    ap.add_argument("--patch-f12", action="store_true", help="Apply F-12 MeshDriver Heathrow ID patch")
    ap.add_argument("--patch-f13a", action="store_true", help="Apply F-13A SCSI Family DFMRemovePlugIns patch")
    ap.add_argument("--patch-f13b", action="store_true", help="Apply F-13B BanditDriver -> Grackle MPC106 Mech #1 patches")
    ap.add_argument("--patch-f15a", action="store_true", help="Apply F-15A PSMotherboard mesh IST Heathrow IRQ 0x0C/DMA 0x00 patch")
    ap.add_argument("--patch-f20", action="store_true", help="Apply F-20 Emulated68KContext Init68KEmulator +16 -> +40 patch")
    ap.add_argument("--patch-f21", action="store_true", help="Apply F-21 PSMotherboard optional /platinum patch")
    ap.add_argument("--patch-f22", action="store_true", help="Apply F-22 PSMotherboard DBAT3 gGrandCentralBase pinning trampoline")
    ap.add_argument("--patch-ram256", action="store_true", help="Apply 256MB RAM MemAllocatorGlobals + Mac OS Loader expansion")
    ap.add_argument("--patch-all", action="store_true", help="Apply all patches defined for the selected --target")
    args = ap.parse_args()

    applied = apply_patches_non_destructive(
        args.src,
        args.dst,
        patch_f11=args.patch_f11 or args.patch_all,
        patch_f12=args.patch_f12 or args.patch_all,
        patch_f13a=args.patch_f13a or args.patch_all,
        patch_f13b=args.patch_f13b or args.patch_all,
        patch_f15a=args.patch_f15a or args.patch_all,
        patch_f20=args.patch_f20 or (args.patch_all and "f20" in TARGET_PATCH_TABLES[args.target]),
        patch_f21=args.patch_f21 or (args.patch_all and "f21" in TARGET_PATCH_TABLES[args.target]),
        patch_f22=args.patch_f22 or (args.patch_all and "f22" in TARGET_PATCH_TABLES[args.target]),
        patch_ram256=args.patch_ram256 or (args.patch_all and "ram256" in TARGET_PATCH_TABLES[args.target]),
        target=args.target,
    )
    for line in applied:
        print(f"APPLIED: {line}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
