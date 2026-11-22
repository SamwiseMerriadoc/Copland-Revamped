#!/usr/bin/env python3
"""
patch_spaz_to_tidewater.py — Beta Milestone B1 ("Tidewater")
Cleanly rebuilds Copland D11E4 Finder's resource fork (fmnu IDs 512 and 518) to rename
the Finder menu title from "\x04Spaz\x00" (6B, word-aligned) to "\x09Tidewater" (10B, word-aligned),
updating resource lengths, resource-map data offsets, and resource header map_off/data_len
within Finder's existing 335,872-byte HFS allocation (leaving 95 bytes of trailing slack).
"""
import hashlib, shutil, struct, sys
from pathlib import Path


def patch_finder_rsrc(rsrc: bytes) -> bytes:
    doff, moff, dlen, mlen = struct.unpack(">IIII", rsrc[:16])
    data_sec = rsrc[doff : doff + dlen]
    map_sec = bytearray(rsrc[moff : moff + mlen])

    tlist_off, nlist_off = struct.unpack(">HH", map_sec[24:28])
    ntypes = struct.unpack(">H", map_sec[tlist_off : tlist_off + 2])[0] + 1

    # Collect all resource references with their (map_ref_off, rtype, rid, rel_off, sz)
    refs = []
    for i in range(ntypes):
        to = tlist_off + 2 + i * 8
        rtype = bytes(map_sec[to : to + 4]).decode("latin1")
        cnt = struct.unpack(">H", map_sec[to + 4 : to + 6])[0] + 1
        ref_off = struct.unpack(">H", map_sec[to + 6 : to + 8])[0]
        for j in range(cnt):
            ro = tlist_off + ref_off + j * 12
            rid = struct.unpack(">h", map_sec[ro : ro + 2])[0]
            attr_off = struct.unpack(">I", map_sec[ro + 4 : ro + 8])[0]
            attr = (attr_off >> 24) & 0xFF
            rel_off = attr_off & 0x00FFFFFF
            rsz = struct.unpack(">I", data_sec[rel_off : rel_off + 4])[0]
            refs.append((ro, rtype, rid, attr, rel_off, rsz))

    # Sort resources by data offset and rebuild data section cleanly
    refs_by_off = sorted(refs, key=lambda x: x[4])
    new_data = bytearray()
    old_to_new_off = {}
    patched_ids = []

    for ro, rtype, rid, attr, rel_off, rsz in refs_by_off:
        old_to_new_off[rel_off] = len(new_data)
        payload = data_sec[rel_off + 4 : rel_off + 4 + rsz]
        if rtype == "fmnu" and b"\x04Spaz\x00" in payload:
            new_payload = payload.replace(b"\x04Spaz\x00", b"\x09Tidewater", 1)
            assert len(new_payload) == len(payload) + 4
            patched_ids.append((rid, len(payload), len(new_payload)))
            payload = new_payload
        new_data.extend(struct.pack(">I", len(payload)))
        new_data.extend(payload)

    assert len(patched_ids) == 2, f"Expected 2 fmnu resources patched, got {patched_ids}"

    # Update every resource-map entry's 24-bit data offset
    for ro, rtype, rid, attr, rel_off, rsz in refs:
        new_rel = old_to_new_off[rel_off]
        map_sec[ro + 4 : ro + 8] = struct.pack(">I", (attr << 24) | (new_rel & 0x00FFFFFF))

    new_dlen = len(new_data)
    new_moff = doff + new_dlen
    new_hdr = struct.pack(">IIII", doff, new_moff, new_dlen, mlen)
    # Resource map starts with a 16-byte copy of the resource header
    map_sec[0:16] = new_hdr

    out = bytearray(new_hdr)
    out.extend(rsrc[16:doff])  # preserve bytes 16..255 (system/app reserved header)
    out.extend(new_data)
    out.extend(map_sec)

    assert len(out) <= len(rsrc), f"Rebuilt rsrc ({len(out)}) exceeds allocated cap ({len(rsrc)})!"
    slack = len(rsrc) - len(out)
    out.extend(b"\x00" * slack)
    print(f"[RSRC REBUILD OK] Patched fmnu {patched_ids} | data_len 0x{dlen:x}->0x{new_dlen:x} | map_off 0x{moff:x}->0x{new_moff:x} | slack={slack} B")
    return bytes(out)


def patch_image(src_img: Path, dst_img: Path):
    dst_img.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src_img, dst_img)
    img = bytearray(dst_img.read_bytes())

    hfs_start = None
    for i in range(1, 32):
        o = i * 512
        if img[o:o+2] == b"PM" and img[o+48:o+80].split(b"\x00")[0] == b"Apple_HFS":
            hfs_start = struct.unpack(">I", img[o+8:o+12])[0]
            break
    hfs_base = hfs_start * 512
    mdb = hfs_base + 1024
    al_sz = struct.unpack(">I", img[mdb+20:mdb+24])[0]
    al_st = struct.unpack(">H", img[mdb+28:mdb+30])[0]
    ab_base = hfs_base + al_st * 512
    ct_exts = [struct.unpack(">HH", img[mdb+150+4*i:mdb+154+4*i]) for i in range(3)]

    def ct_phys(lo):
        rem = lo
        for st, cnt in ct_exts:
            if cnt == 0: continue
            bl = cnt * al_sz
            if rem < bl: return ab_base + st * al_sz + rem
            rem -= bl

    n0 = ct_phys(0)
    nsz = struct.unpack(">H", img[n0+32:n0+34])[0]
    node = struct.unpack(">I", img[n0+24:n0+28])[0]
    seen = set()
    while node and node not in seen:
        seen.add(node)
        no = ct_phys(node * nsz)
        flink = struct.unpack(">I", img[no:no+4])[0]
        if img[no+8] == 0xFF:
            nrecs = struct.unpack(">H", img[no+10:no+12])[0]
            for r in range(nrecs):
                ro = struct.unpack(">H", img[no+nsz-2*(r+1):no+nsz-2*r])[0]
                rec = no + ro
                klen = img[rec]
                if klen == 0: continue
                par = struct.unpack(">I", img[rec+2:rec+6])[0]
                nlen = img[rec+6]
                name = img[rec+7:rec+7+nlen].decode("mac_roman", errors="replace")
                doff = 1 + klen + ((1 + klen) % 2)
                if img[rec+doff] == 2 and name == "Finder" and par == 16:
                    rlen = struct.unpack(">I", img[rec+doff+36:rec+doff+40])[0]
                    rext = [struct.unpack(">HH", img[rec+doff+86+4*i:rec+doff+90+4*i]) for i in range(3)]
                    old_rsrc = bytearray()
                    for st, cnt in rext:
                        if cnt: old_rsrc.extend(img[ab_base+st*al_sz : ab_base+(st+cnt)*al_sz])
                    new_rsrc = patch_finder_rsrc(bytes(old_rsrc[:rlen]))
                    # Write back across extents
                    pos = 0
                    for st, cnt in rext:
                        if cnt == 0: continue
                        bl = cnt * al_sz
                        chunk = new_rsrc[pos:pos+bl]
                        img[ab_base+st*al_sz : ab_base+st*al_sz+len(chunk)] = chunk
                        pos += len(chunk)
                    dst_img.write_bytes(bytes(img))
                    print(f"[IMAGE OK] {dst_img.name} SHA-256={hashlib.sha256(bytes(img)).hexdigest()[:16]}...")
                    return
        node = flink
    raise RuntimeError("Finder (parent=16) not found!")


if __name__ == "__main__":
    src = Path("artifacts/copland_emu/copland_standalone_v3.img").resolve()
    dst = Path("artifacts/copland_emu/b1_tidewater/copland_b1_tidewater.img").resolve()
    patch_image(src, dst)
