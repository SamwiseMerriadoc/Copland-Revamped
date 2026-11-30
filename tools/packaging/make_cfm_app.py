#!/usr/bin/env python3
"""
make_cfm_app.py — Package a PEF code fragment as a Copland/Mac OS PowerPC application.

Produces a classic resource fork holding:
  * `cfrg` 0 — version-1 code fragment resource with one `pwpc` member: usage kApplicationCFrag,
    location kDataForkCFragLocator, offset 0, length 0 (whole data fork). The member layout is
    the one used by every PowerPC application shipped in Copland D11E4 (MonitorsCP.ppc,
    StartupOpenTptATBC, GXSlidemaster); only the member name and size differ.
  * `SIZE` -1 — partition request (flags as in D11E4's MonitorsCP.ppc unless overridden).
and wraps data fork + resource fork + Finder info in a MacBinary II file suitable for
`hcopy -m` (hfsutils). Nothing here touches a disk image.
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

# cfrg member prefix shared by D11E4's MonitorsCP.ppc and StartupOpenTptATBC (bytes after the
# 32-byte header, up to and including the extension count), copied verbatim.
_CFRG_HEADER = bytes.fromhex("00000000" "00000000" "00000001" "00000000" "00000000" "00000000" "00000000" "00000001")
# Member fields: architecture 'pwpc'; reservedA/B, updateLevel; currentVersion; oldDefVersion;
# appStackSize 0x00010000 (64 KiB); appSubdirID 0; usage 1 (kApplicationCFrag); where 1
# (kDataForkCFragLocator); offset 0; length 0 (whole fork); uWhere1/2; extensionCount 0.
_CFRG_MEMBER_PREFIX = bytes.fromhex(
    "70777063" "0000" "00" "00" "00000000" "00000000" "00010000" "0000" "01" "01"
    "00000000" "00000000" "00000000" "0000" "0000")


def cfrg_resource(name: str) -> bytes:
    raw = name.encode("mac_roman")
    pname = bytes([len(raw)]) + raw
    body = _CFRG_MEMBER_PREFIX
    size = len(body) + 2 + len(pname)
    size += (-size) % 4                       # members are 4-byte aligned
    member = body + struct.pack(">H", size) + pname
    member += bytes(size - len(member))
    return _CFRG_HEADER + member


def size_resource(preferred: int, minimum: int, flags: int = 0x58E0) -> bytes:
    return struct.pack(">HII", flags, preferred, minimum)


def resource_fork(resources: list[tuple[bytes, int, bytes]]) -> bytes:
    """Build a classic resource fork from (type4, id, payload) triples (no names, attrs 0)."""
    data = bytearray()
    offs = []
    for _, _, payload in resources:
        offs.append(len(data))
        data += struct.pack(">I", len(payload)) + payload
    types: list[bytes] = []
    for t, _, _ in resources:
        if t not in types:
            types.append(t)
    tlist = bytearray(struct.pack(">H", len(types) - 1))
    refs = bytearray()
    reflist_base = 2 + 8 * len(types)
    for t in types:
        members = [(rid, offs[i]) for i, (tt, rid, _) in enumerate(resources) if tt == t]
        tlist += t + struct.pack(">HH", len(members) - 1, reflist_base + len(refs))
        for rid, off in members:
            refs += struct.pack(">hHI", rid, 0xFFFF, off & 0xFFFFFF) + bytes(4)
    doff = 256
    map_body = bytearray(16) + struct.pack(">IHHHH", 0, 0, 0, 28, 28 + len(tlist) + len(refs)) + tlist + refs
    header = struct.pack(">IIII", doff, doff + len(data), len(data), len(map_body))
    map_body[0:16] = header
    return bytes(header + bytes(240) + data + map_body)


def _crc_ccitt(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def macbinary2(name: str, ftype: bytes, creator: bytes, data_fork: bytes, rsrc_fork: bytes) -> bytes:
    raw = name.encode("mac_roman")
    if not 1 <= len(raw) <= 31:
        raise ValueError("Mac file name must be 1..31 bytes")
    h = bytearray(128)
    h[1] = len(raw)
    h[2 : 2 + len(raw)] = raw
    h[65:69], h[69:73] = ftype, creator
    struct.pack_into(">II", h, 83, len(data_fork), len(rsrc_fork))
    h[122] = h[123] = 129                      # MacBinary II version / minimum version
    struct.pack_into(">H", h, 124, _crc_ccitt(bytes(h[:124])))

    def pad(b: bytes) -> bytes:
        return b + bytes((-len(b)) % 128)

    return bytes(h) + pad(data_fork) + pad(rsrc_fork)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Package a PEF as a Copland PowerPC application (MacBinary II)")
    ap.add_argument("pef", type=Path)
    ap.add_argument("--name", required=True, help="Mac file name (also the cfrg member name)")
    ap.add_argument("--type", default="APPL")
    ap.add_argument("--creator", default="CSTS")
    ap.add_argument("--size-kb", type=int, default=2048, help="SIZE preferred/minimum partition (KiB)")
    ap.add_argument("--out", type=Path, required=True, help="Output MacBinary II file")
    args = ap.parse_args(argv)
    pef = args.pef.read_bytes()
    if pef[:12] != b"Joy!peffpwpc":
        ap.error("input is not a PowerPC PEF container")
    rsrc = resource_fork([(b"cfrg", 0, cfrg_resource(args.name)),
                          (b"SIZE", -1, size_resource(args.size_kb * 1024, args.size_kb * 1024))])
    mb = macbinary2(args.name, args.type.encode("mac_roman"), args.creator.encode("mac_roman"), pef, rsrc)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(mb)
    print(f"[APP OK] {args.out.name}: data {len(pef):,} B, rsrc {len(rsrc):,} B, type {args.type}/{args.creator}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
