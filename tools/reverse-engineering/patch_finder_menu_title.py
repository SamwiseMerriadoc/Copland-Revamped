#!/usr/bin/env python3
"""
patch_finder_menu_title.py — Rename the Copland D11E4 Finder's milestone menu title.

The Finder menu that carries the milestone codename ("Spaz" in stock D11E4, "Tidewater" in
Beta B1, "Outer Banks" in Beta B2/B2-S, "Piedmont" from Beta B3) is the title Pascal string
of Finder resources `fmnu` 512 and 518. The string is padded to an even length and is followed
directly by the menu's first item, so a rename changes each resource's length.

This tool generalises `patch_spaz_to_outer_banks.py`: it rebuilds the Finder resource fork
with the new title in both `fmnu` resources, re-packs every resource's data, rewrites all
resource-map data offsets and the fork header, and keeps the fork's logical length unchanged
(trailing slack absorbs the size difference). The HFS catalog is not modified.

Usage (Rule 15: never in place unless --in-place):
    python3 tools/reverse-engineering/patch_finder_menu_title.py \
        --src copland_b2s.img --out copland_b3.img --from "Outer Banks" --to "Piedmont"
"""
from __future__ import annotations

import argparse
import hashlib
import struct
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
FINDER_PATH_SUFFIX = ":Mac OS Folder:Finder"
TITLE_FMNU_IDS = (512, 518)


def title_pstring(title: str) -> bytes:
    """Encode a menu title as an even-length (zero-padded) Mac Roman Pascal string."""
    raw = title.encode("mac_roman")
    if not 1 <= len(raw) <= 255:
        raise ValueError(f"Menu title must be 1..255 bytes in Mac Roman, got {len(raw)}")
    ps = bytes([len(raw)]) + raw
    return ps + (b"\x00" if len(ps) % 2 else b"")


def _parse_resource_fork(rsrc: bytes):
    doff, moff, dlen, mlen = struct.unpack(">IIII", rsrc[:16])
    if doff + dlen > len(rsrc) or moff + mlen > len(rsrc):
        raise ValueError("Resource fork header points outside the fork")
    data_sec = rsrc[doff : doff + dlen]
    map_sec = bytearray(rsrc[moff : moff + mlen])
    tlist_off = struct.unpack(">H", map_sec[24:26])[0]
    ntypes = struct.unpack(">H", map_sec[tlist_off : tlist_off + 2])[0] + 1
    refs = []
    for i in range(ntypes):
        to = tlist_off + 2 + i * 8
        rtype = bytes(map_sec[to : to + 4])
        cnt = struct.unpack(">H", map_sec[to + 4 : to + 6])[0] + 1
        ref_off = struct.unpack(">H", map_sec[to + 6 : to + 8])[0]
        for j in range(cnt):
            ro = tlist_off + ref_off + j * 12
            rid = struct.unpack(">h", map_sec[ro : ro + 2])[0]
            attr_off = struct.unpack(">I", map_sec[ro + 4 : ro + 8])[0]
            rel_off = attr_off & 0x00FFFFFF
            rsz = struct.unpack(">I", data_sec[rel_off : rel_off + 4])[0]
            refs.append({"ro": ro, "type": rtype, "id": rid, "attr": attr_off >> 24, "off": rel_off, "size": rsz})
    return doff, moff, dlen, mlen, data_sec, map_sec, refs


def rename_menu_title(rsrc: bytes, old: str, new: str) -> tuple[bytes, list[dict]]:
    """Return a rebuilt resource fork (same length as `rsrc`) with the Finder menu title renamed.

    Exactly the `fmnu` resources in TITLE_FMNU_IDS must each contain the old title string once.
    """
    old_ps, new_ps = title_pstring(old), title_pstring(new)
    doff, moff, dlen, mlen, data_sec, map_sec, refs = _parse_resource_fork(rsrc)

    new_data = bytearray()
    new_off: dict[int, int] = {}
    patched: list[dict] = []
    for ref in sorted(refs, key=lambda r: r["off"]):
        if ref["off"] in new_off:          # shared data (multiple refs to one payload)
            continue
        payload = data_sec[ref["off"] + 4 : ref["off"] + 4 + ref["size"]]
        if ref["type"] == b"fmnu" and ref["id"] in TITLE_FMNU_IDS:
            if payload.count(old_ps) != 1:
                raise ValueError(f"fmnu {ref['id']}: expected the title {old!r} exactly once, "
                                 f"found {payload.count(old_ps)}")
            payload = payload.replace(old_ps, new_ps, 1)
            patched.append({"id": ref["id"], "old_size": ref["size"], "new_size": len(payload)})
        new_off[ref["off"]] = len(new_data)
        new_data += struct.pack(">I", len(payload)) + payload

    if sorted(p["id"] for p in patched) != sorted(TITLE_FMNU_IDS):
        raise ValueError(f"Expected fmnu {TITLE_FMNU_IDS} to carry the title, patched {patched}")

    for ref in refs:
        map_sec[ref["ro"] + 4 : ref["ro"] + 8] = struct.pack(">I", (ref["attr"] << 24) | new_off[ref["off"]])
    new_dlen = len(new_data)
    new_moff = doff + new_dlen
    header = struct.pack(">IIII", doff, new_moff, new_dlen, mlen)
    map_sec[0:16] = header            # the map starts with a copy of the fork header

    out = bytearray(header) + rsrc[16:doff] + new_data + map_sec
    if len(out) > len(rsrc):
        raise ValueError(f"Renamed fork needs {len(out) - len(rsrc)} more bytes than the existing logical length")
    slack = len(rsrc) - len(out)
    out += b"\x00" * slack
    return bytes(out), patched


def read_finder_title(rsrc: bytes) -> str:
    """Return the current menu title from fmnu 512 (the title is the first Pascal string at offset 12)."""
    _, _, _, _, data_sec, _, refs = _parse_resource_fork(rsrc)
    ref = next(r for r in refs if r["type"] == b"fmnu" and r["id"] == TITLE_FMNU_IDS[0])
    payload = data_sec[ref["off"] + 4 : ref["off"] + 4 + ref["size"]]
    n = payload[12]
    return payload[13 : 13 + n].decode("mac_roman")


def rename_in_image(img: bytearray, old: str, new: str) -> dict:
    """Rename the Finder menu title inside a classic-HFS Copland disk image buffer (in memory)."""
    sys.path.insert(0, str(REPO_ROOT / "tools/image-analysis"))
    import b2s_golden_patcher as gp  # noqa: E402

    vol = gp.parse_hfs_volume(img)
    ct = gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    _, files = gp._parse_catalog_raw(ct)
    finder = gp._find_catalog_file(files, FINDER_PATH_SUFFIX)
    rsrc = gp.read_fork(img, vol, finder.r_exts, finder.r_lg_len)
    before = read_finder_title(rsrc)
    new_rsrc, patched = rename_menu_title(rsrc, old, new)
    gp.write_fork(img, vol, finder.r_exts, new_rsrc)
    after = read_finder_title(new_rsrc)
    if after != new:
        raise RuntimeError(f"Post-patch title readback {after!r} != {new!r}")
    return {"file": finder.path, "title_before": before, "title_after": after, "fmnu": patched,
            "rsrc_logical_len": finder.r_lg_len}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Rename the Copland D11E4 Finder milestone menu title")
    ap.add_argument("--src", required=True, type=Path, help="Source disk image")
    ap.add_argument("--out", type=Path, default=None, help="Output image (must differ from --src unless --in-place)")
    ap.add_argument("--in-place", action="store_true", help="Explicitly allow modifying --src in place")
    ap.add_argument("--from", dest="old", default="Outer Banks", help="Current title (default: Outer Banks)")
    ap.add_argument("--to", dest="new", default="Piedmont", help="New title (default: Piedmont)")
    args = ap.parse_args(argv)

    src = args.src.resolve()
    if args.out is None and not args.in_place:
        ap.error("Refusing in-place write without --in-place or a distinct --out path (Rule 15)")
    dst = src if args.out is None else args.out.resolve()
    if dst == src and not args.in_place:
        ap.error("Refusing src == dst write without explicit --in-place (Rule 15)")

    img = bytearray(src.read_bytes())
    report = rename_in_image(img, args.old, args.new)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(bytes(img))
    report["dst"] = str(dst)
    report["dst_sha256"] = hashlib.sha256(img).hexdigest()
    print(report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
