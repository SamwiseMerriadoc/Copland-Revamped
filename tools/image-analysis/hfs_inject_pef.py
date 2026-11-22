#!/usr/bin/env python3
"""
hfs_inject_pef.py — Copland D11E4 Alpha Milestone A1 (v2.1) HFS In-Place PEF Data-Fork Injector
Replaces the data fork of a target file inside an APM/HFS disk image while strictly preserving:
  - Its Macintosh cfrg resource fork (SHA-256 verified before and after injection),
  - Its HFS CNID, type/creator, and allocated physical extents,
  - Updating the HFS Catalog B-tree logical data-fork length (dlen) cleanly.
"""
import struct, sys, hashlib
from pathlib import Path

def _read_extents(img: bytearray, ab_base: int, al_blk_sz: int, exts: list, length: int) -> bytes:
    out = bytearray()
    rem = length
    for st, cnt in exts:
        if cnt == 0 or rem <= 0:
            continue
        take = min(rem, cnt * al_blk_sz)
        p_off = ab_base + st * al_blk_sz
        out.extend(img[p_off:p_off+take])
        rem -= take
    return bytes(out)

def inject_pef_into_hfs(img_path: Path, target_name: str, new_pef_path: Path):
    img = bytearray(img_path.read_bytes())
    new_pef = new_pef_path.read_bytes()
    assert new_pef[:8] == b"Joy!peff", "Refusing to inject non-PEF binary!"

    # Locate Apple_HFS partition in APM
    hfs_start = None
    for i in range(1, 32):
        off = i * 512
        if img[off:off+2] == b"PM":
            ptype = img[off+48:off+80].split(b"\x00")[0].decode("latin1")
            if ptype == "Apple_HFS":
                hfs_start = struct.unpack(">I", img[off+8:off+12])[0]
                break
    assert hfs_start is not None, "Apple_HFS partition not found"

    hfs_base = hfs_start * 512
    mdb = hfs_base + 1024
    drAlBlkSiz = struct.unpack(">I", img[mdb+20:mdb+24])[0]
    drAlBlSt   = struct.unpack(">H", img[mdb+28:mdb+30])[0]
    drCTExtRec = [struct.unpack(">HH", img[mdb+150+4*i:mdb+154+4*i]) for i in range(3)]
    ab_base = hfs_base + drAlBlSt * 512

    # Map logical catalog offset -> physical image offset
    ct_extents = [(ab_base + st * drAlBlkSiz, cnt * drAlBlkSiz) for st, cnt in drCTExtRec if cnt > 0]
    def ct_phys(log_off: int) -> int:
        rem = log_off
        for pbase, plen in ct_extents:
            if rem < plen:
                return pbase + rem
            rem -= plen
        raise ValueError("Catalog offset out of bounds")

    # Read header node
    n0 = ct_phys(0)
    node_sz = struct.unpack(">H", img[n0+32:n0+34])[0]
    first_leaf = struct.unpack(">I", img[n0+24:n0+28])[0]

    node = first_leaf
    seen = set()
    while node != 0 and node not in seen:
        seen.add(node)
        no = ct_phys(node * node_sz)
        flink = struct.unpack(">I", img[no:no+4])[0]
        kind = img[no+8]
        nrecs = struct.unpack(">H", img[no+10:no+12])[0]
        if kind == 0xFF:
            for r in range(nrecs):
                roff = struct.unpack(">H", img[no+node_sz-2*(r+1):no+node_sz-2*r])[0]
                rec_off = no + roff
                klen = img[rec_off]
                if klen == 0: continue
                nlen = img[rec_off+6]
                name = img[rec_off+7:rec_off+7+nlen].decode("mac_roman", errors="replace")
                data_off = 1 + klen
                if data_off % 2: data_off += 1
                rtype = img[rec_off + data_off]
                if rtype == 2 and name == target_name:
                    old_dlen = struct.unpack(">I", img[rec_off+data_off+26:rec_off+data_off+30])[0]
                    old_dpy  = struct.unpack(">I", img[rec_off+data_off+30:rec_off+data_off+34])[0]
                    old_rlen = struct.unpack(">I", img[rec_off+data_off+36:rec_off+data_off+40])[0]
                    dext = [struct.unpack(">HH", img[rec_off+data_off+74+4*i:rec_off+data_off+78+4*i]) for i in range(3)]
                    rext = [struct.unpack(">HH", img[rec_off+data_off+86+4*i:rec_off+data_off+90+4*i]) for i in range(3)]
                    cap = sum(cnt * drAlBlkSiz for _, cnt in dext)
                    assert len(new_pef) <= cap, f"New PEF ({len(new_pef)} B) exceeds allocated HFS capacity ({cap} B)!"
                    assert old_rlen > 0, f"Target {target_name!r} has empty resource fork (missing cfrg)!"

                    rsrc_before = hashlib.sha256(_read_extents(img, ab_base, drAlBlkSiz, rext, old_rlen)).hexdigest()

                    # Write new PEF into existing data-fork extents (zero-padding remainder of allocated blocks)
                    padded = new_pef + b"\x00" * (cap - len(new_pef))
                    pos = 0
                    for st, cnt in dext:
                        if cnt == 0: continue
                        p_off = ab_base + st * drAlBlkSiz
                        blen = cnt * drAlBlkSiz
                        img[p_off:p_off+blen] = padded[pos:pos+blen]
                        pos += blen

                    # Update logical data-fork length (dlen) in HFS Catalog B-tree; leave rsrc fork untouched
                    img[rec_off+data_off+26:rec_off+data_off+30] = struct.pack(">I", len(new_pef))
                    rsrc_after = hashlib.sha256(_read_extents(img, ab_base, drAlBlkSiz, rext, old_rlen)).hexdigest()
                    assert rsrc_before == rsrc_after, "FATAL: Resource fork modified during data-fork injection!"

                    img_path.write_bytes(bytes(img))
                    print(f"[INJECT OK] {target_name}: dlen {old_dlen:,} -> {len(new_pef):,} B (dpy={old_dpy:,} B, cap={cap:,} B, rsrc={old_rlen:,} B sha={rsrc_after[:12]} UNTOUCHED) | new pef sha={hashlib.sha256(new_pef).hexdigest()[:12]}")
                    return
        node = flink
    raise RuntimeError(f"Target file {target_name!r} not found in HFS catalog!")

if __name__ == "__main__":
    inject_pef_into_hfs(Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3]))
