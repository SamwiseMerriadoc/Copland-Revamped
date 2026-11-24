#!/usr/bin/env python3
"""
hfs_inject_pef.py — Copland D11E4 HFS PEF Data-Fork Injector (Rule 15 safe)
Replaces the data fork of a target file inside an APM/HFS disk image while strictly preserving:
  - Its Macintosh cfrg resource fork (SHA-256 verified before and after injection),
  - Its HFS CNID, type/creator, and allocated physical extents,
  - Updating the HFS Catalog B-tree logical data-fork length (dlen) cleanly.

Enforces non-destructive src != dst by default (pass --in-place to modify src directly)
and validates classic HFS Master Directory Block + B-tree header invariants before writing.
"""
import argparse
import hashlib
import shutil
import struct
import sys
from pathlib import Path


def _read_extents(img: bytearray, ab_base: int, al_blk_sz: int, exts: list, length: int) -> bytes:
    out = bytearray()
    rem = length
    for st, cnt in exts:
        if cnt == 0 or rem <= 0:
            continue
        take = min(rem, cnt * al_blk_sz)
        p_off = ab_base + st * al_blk_sz
        if p_off < 0 or p_off + take > len(img):
            raise ValueError(f"Extent out of image bounds: off={p_off} take={take} size={len(img)}")
        out.extend(img[p_off : p_off + take])
        rem -= take
    return bytes(out)


def inject_pef_into_hfs(
    src_img_path: Path,
    target_name: str,
    new_pef_path: Path,
    dst_img_path: Path | None = None,
    in_place: bool = False,
) -> dict:
    src_resolved = src_img_path.resolve()
    if dst_img_path is None:
        if not in_place:
            raise ValueError("Refusing in-place write without --in-place or distinct --out path (Rule 15)")
        dst_resolved = src_resolved
    else:
        dst_resolved = dst_img_path.resolve()
        if dst_resolved == src_resolved and not in_place:
            raise ValueError("Refusing src == dst write without explicit --in-place (Rule 15)")

    new_pef = new_pef_path.read_bytes()
    if new_pef[:8] != b"Joy!peff":
        raise ValueError("Refusing to inject non-PEF binary (missing Joy!peff magic)")

    img = bytearray(src_resolved.read_bytes())

    # Locate Apple_HFS partition in APM
    hfs_start = None
    for i in range(1, 32):
        off = i * 512
        if off + 80 > len(img):
            break
        if img[off : off + 2] == b"PM":
            ptype = img[off + 48 : off + 80].split(b"\x00")[0].decode("latin1", errors="replace")
            if ptype == "Apple_HFS":
                hfs_start = struct.unpack(">I", img[off + 8 : off + 12])[0]
                break
    if hfs_start is None:
        raise ValueError("Apple_HFS partition not found in APM")

    hfs_base = hfs_start * 512
    mdb = hfs_base + 1024
    if mdb + 162 > len(img):
        raise ValueError("HFS Master Directory Block out of image bounds")
    if img[mdb : mdb + 2] != b"BD":
        raise ValueError(f"Invalid classic HFS MDB signature: {img[mdb:mdb+2]!r} (expected b'BD')")

    drAlBlkSiz = struct.unpack(">I", img[mdb + 20 : mdb + 24])[0]
    drAlBlSt = struct.unpack(">H", img[mdb + 28 : mdb + 30])[0]
    if drAlBlkSiz < 512 or drAlBlkSiz > 1048576 or (drAlBlkSiz & (drAlBlkSiz - 1)) != 0:
        raise ValueError(f"Invalid HFS drAlBlkSiz={drAlBlkSiz}")
    drCTExtRec = [struct.unpack(">HH", img[mdb + 150 + 4 * i : mdb + 154 + 4 * i]) for i in range(3)]
    ab_base = hfs_base + drAlBlSt * 512

    ct_extents = [(ab_base + st * drAlBlkSiz, cnt * drAlBlkSiz) for st, cnt in drCTExtRec if cnt > 0]
    if not ct_extents:
        raise ValueError("Empty HFS Catalog extent record")

    def ct_phys(log_off: int) -> int:
        rem = log_off
        for pbase, plen in ct_extents:
            if rem < plen:
                return pbase + rem
            rem -= plen
        raise ValueError("Catalog offset out of bounds")

    n0 = ct_phys(0)
    if img[n0 + 8] != 0x01:
        raise ValueError(f"Catalog node 0 is not a B-tree header node (ndType=0x{img[n0+8]:02x})")
    node_sz = struct.unpack(">H", img[n0 + 32 : n0 + 34])[0]
    if node_sz != 512:
        raise ValueError(f"Unexpected classic HFS B-tree node size: {node_sz}")
    first_leaf = struct.unpack(">I", img[n0 + 24 : n0 + 28])[0]

    node = first_leaf
    seen = set()
    while node != 0 and node not in seen:
        seen.add(node)
        no = ct_phys(node * node_sz)
        flink = struct.unpack(">I", img[no : no + 4])[0]
        kind = img[no + 8]
        nrecs = struct.unpack(">H", img[no + 10 : no + 12])[0]
        if kind == 0xFF:
            for r in range(nrecs):
                roff = struct.unpack(">H", img[no + node_sz - 2 * (r + 1) : no + node_sz - 2 * r])[0]
                rec_off = no + roff
                klen = img[rec_off]
                if klen == 0:
                    continue
                nlen = img[rec_off + 6]
                name = img[rec_off + 7 : rec_off + 7 + nlen].decode("mac_roman", errors="replace")
                data_off = 1 + klen
                if data_off % 2:
                    data_off += 1
                rtype = img[rec_off + data_off]
                if rtype == 2 and name == target_name:
                    old_dlen = struct.unpack(">I", img[rec_off + data_off + 26 : rec_off + data_off + 30])[0]
                    old_dpy = struct.unpack(">I", img[rec_off + data_off + 30 : rec_off + data_off + 34])[0]
                    old_rlen = struct.unpack(">I", img[rec_off + data_off + 36 : rec_off + data_off + 40])[0]
                    dext = [struct.unpack(">HH", img[rec_off + data_off + 74 + 4 * i : rec_off + data_off + 78 + 4 * i]) for i in range(3)]
                    rext = [struct.unpack(">HH", img[rec_off + data_off + 86 + 4 * i : rec_off + data_off + 90 + 4 * i]) for i in range(3)]
                    cap = sum(cnt * drAlBlkSiz for _, cnt in dext)
                    if len(new_pef) > cap:
                        raise ValueError(f"New PEF ({len(new_pef)} B) exceeds allocated HFS capacity ({cap} B)")
                    if old_rlen == 0:
                        raise ValueError(f"Target {target_name!r} has empty resource fork (missing cfrg)")

                    rsrc_before = hashlib.sha256(_read_extents(img, ab_base, drAlBlkSiz, rext, old_rlen)).hexdigest()

                    padded = new_pef + b"\x00" * (cap - len(new_pef))
                    pos = 0
                    for st, cnt in dext:
                        if cnt == 0:
                            continue
                        p_off = ab_base + st * drAlBlkSiz
                        blen = cnt * drAlBlkSiz
                        img[p_off : p_off + blen] = padded[pos : pos + blen]
                        pos += blen

                    img[rec_off + data_off + 26 : rec_off + data_off + 30] = struct.pack(">I", len(new_pef))
                    rsrc_after = hashlib.sha256(_read_extents(img, ab_base, drAlBlkSiz, rext, old_rlen)).hexdigest()
                    if rsrc_before != rsrc_after:
                        raise RuntimeError("FATAL: Resource fork modified during data-fork injection!")

                    if dst_resolved != src_resolved:
                        dst_resolved.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copyfile(src_resolved, dst_resolved)
                    dst_resolved.write_bytes(bytes(img))
                    pef_sha = hashlib.sha256(new_pef).hexdigest()
                    print(
                        f"[INJECT OK] {target_name}: dlen {old_dlen:,} -> {len(new_pef):,} B "
                        f"(dpy={old_dpy:,} B, cap={cap:,} B, rsrc={old_rlen:,} B sha={rsrc_after[:12]} UNTOUCHED) "
                        f"| new pef sha={pef_sha[:12]}"
                    )
                    return {
                        "target": target_name,
                        "old_dlen": old_dlen,
                        "new_dlen": len(new_pef),
                        "rsrc_sha256": rsrc_after,
                        "pef_sha256": pef_sha,
                    }
        node = flink
    raise RuntimeError(f"Target file {target_name!r} not found in HFS catalog!")


def main() -> int:
    ap = argparse.ArgumentParser(description="Inject a PEF data fork into a classic HFS disk image safely.")
    ap.add_argument("src_img", type=Path, help="Source HFS disk image")
    ap.add_argument("target_name", help="Target HFS catalog filename (e.g., PageAllocator)")
    ap.add_argument("new_pef", type=Path, help="Path to replacement PEF binary")
    ap.add_argument("--out", type=Path, default=None, help="Output image path (required unless --in-place)")
    ap.add_argument("--in-place", action="store_true", help="Explicitly permit modifying src_img in place")
    args = ap.parse_args()
    inject_pef_into_hfs(args.src_img, args.target_name, args.new_pef, dst_img_path=args.out, in_place=args.in_place)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
