#!/usr/bin/env python3
"""
b2s_golden_patcher.py — Reproducible Copland D11E4 B2-S (& Gossamer) Golden Image Builder

Builds a patched Copland Beta B2-S ("Outer Banks") disk image non-destructively (Rule 15:
refuses src == dst unless --in-place is explicitly specified) by:
  1. Optional Gossamer F-11..F-21 pre-patches (--gossamer) applied before volume repack.
  2. Lossless HFS volume expansion (--expand-mb 256, 2048 B -> 4096 B allocation blocks)
     preserving Apple_MacOSPrep, boot blocks, CNIDs, FolderInfo/finder blessings, and B-trees.
  3. HFS Catalog-resolved, pattern-verified B2-S binary patches (immune to raw disk offset
     shifts and guaranteed never to touch VM swap backing files):
       - TimeManager.c:323 (System Libraries:Timer)
       - Mac OS Loader initializePermanentPool 64 KB -> 2 MB (Mac OS Loader)
       - MemAllocatorGlobals 4x1 MB BSS + exported globals (System Libraries:MemAllocatorGlobals)
       - MemAllocators 1 MB chunks (System Libraries:MemAllocators)
       - F-01 QuickDraw _eDisposePixPat (System Libraries:Quickdraw)
       - B2 Finder asserts (7x List.cp, 3x FSObject.cp, Copy.cp:1463) + F-02 CheckBeingCopied (Finder)
       - F-04 WindowReference.c:328 Hop 1+2 (System Libraries:Windows:Windows)
       - F-05 VolumeCache::Synchronize (System Libraries:IconServer & Navigation)
       - F-06 DialogsAuxInfo.c:372 GetDialogItemPtr (System Libraries:Dialogs)
       - F-23a/b WindowNudging.c:685 ProcessInfoRec init + :708 nudge AE param type (System Libraries:Windows:Windows)
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import shutil
import struct
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_BOOT_DIR = REPO_ROOT / "tools" / "boot"
TOOLS_RE_DIR = REPO_ROOT / "tools" / "reverse-engineering"


@dataclass(frozen=True)
class CatalogFileEntry:
    """Resolved HFS Catalog file record."""

    path: str
    name: str
    cnid: int
    par_id: int
    leaf_node: int
    record_off: int
    data_off: int
    d_lg_len: int
    d_py_len: int
    r_lg_len: int
    r_py_len: int
    d_exts: tuple[tuple[int, int], ...]
    r_exts: tuple[tuple[int, int], ...]


@dataclass(frozen=True)
class HFSVolume:
    """Parsed APM + classic HFS Master Directory Block layout."""

    ddm_blk_count: int
    hfs_pm_idx: int
    hfs_start_sec: int
    hfs_part_secs: int
    hfs_base: int
    mdb_bytes: bytes
    dr_nm_al_blks: int
    dr_al_blk_siz: int
    dr_vbm_st: int
    dr_al_bl_st: int
    ab_base: int
    xt_fl_sz: int
    xt_exts: tuple[tuple[int, int], ...]
    ct_fl_sz: int
    ct_exts: tuple[tuple[int, int], ...]


def parse_hfs_volume(img: bytearray | bytes) -> HFSVolume:
    """Parse Apple Partition Map and primary HFS MDB."""
    if len(img) < 2048 or img[:2] != b"ER":
        raise ValueError("Missing Apple Device Descriptor Map (ER) at sector 0")
    ddm_blk_sz, ddm_blk_cnt = struct.unpack(">HI", img[2:8])
    if ddm_blk_sz != 512:
        raise ValueError(f"Unsupported DDM block size {ddm_blk_sz} (expected 512)")

    hfs_pm_idx = None
    hfs_start_sec = 0
    hfs_part_secs = 0
    for idx in range(1, 64):
        off = idx * 512
        if off + 96 > len(img):
            break
        if img[off : off + 2] != b"PM":
            continue
        pystart, pblkc = struct.unpack(">II", img[off + 8 : off + 16])
        ptype = img[off + 48 : off + 80].split(b"\x00", 1)[0].decode("latin1", errors="replace")
        if ptype == "Apple_HFS":
            hfs_pm_idx = idx
            hfs_start_sec = pystart
            hfs_part_secs = pblkc
            break
    if hfs_pm_idx is None:
        raise ValueError("Apple_HFS partition not found in APM")

    hfs_base = hfs_start_sec * 512
    mdb_off = hfs_base + 1024
    if mdb_off + 162 > len(img):
        raise ValueError("HFS MDB out of image bounds")
    mdb = bytes(img[mdb_off : mdb_off + 162])
    if mdb[:2] != b"BD":
        raise ValueError(f"Invalid HFS MDB signature {mdb[:2]!r} (expected b'BD')")

    dr_vbm_st = struct.unpack(">H", mdb[14:16])[0]
    dr_nm_al_blks = struct.unpack(">H", mdb[18:20])[0]
    dr_al_blk_siz = struct.unpack(">I", mdb[20:24])[0]
    dr_al_bl_st = struct.unpack(">H", mdb[28:30])[0]
    if dr_al_blk_siz < 512 or (dr_al_blk_siz & (dr_al_blk_siz - 1)) != 0:
        raise ValueError(f"Invalid HFS drAlBlkSiz={dr_al_blk_siz}")

    xt_fl_sz = struct.unpack(">I", mdb[130:134])[0]
    xt_raw = struct.unpack(">6H", mdb[134:146])
    xt_exts = tuple((xt_raw[i], xt_raw[i + 1]) for i in range(0, 6, 2))
    ct_fl_sz = struct.unpack(">I", mdb[146:150])[0]
    ct_raw = struct.unpack(">6H", mdb[150:162])
    ct_exts = tuple((ct_raw[i], ct_raw[i + 1]) for i in range(0, 6, 2))

    return HFSVolume(
        ddm_blk_count=ddm_blk_cnt,
        hfs_pm_idx=hfs_pm_idx,
        hfs_start_sec=hfs_start_sec,
        hfs_part_secs=hfs_part_secs,
        hfs_base=hfs_base,
        mdb_bytes=mdb,
        dr_nm_al_blks=dr_nm_al_blks,
        dr_al_blk_siz=dr_al_blk_siz,
        dr_vbm_st=dr_vbm_st,
        dr_al_bl_st=dr_al_bl_st,
        ab_base=hfs_base + dr_al_bl_st * 512,
        xt_fl_sz=xt_fl_sz,
        xt_exts=xt_exts,
        ct_fl_sz=ct_fl_sz,
        ct_exts=ct_exts,
    )


def read_fork(
    img: bytearray | bytes,
    vol: HFSVolume,
    exts: tuple[tuple[int, int], ...],
    length: int,
) -> bytearray:
    """Read logical fork bytes sequentially across HFS extent descriptors."""
    out = bytearray()
    rem = length
    for st, cnt in exts:
        if cnt == 0 or rem <= 0:
            break
        take = min(rem, cnt * vol.dr_al_blk_siz)
        p_off = vol.ab_base + st * vol.dr_al_blk_siz
        if p_off < 0 or p_off + take > len(img):
            raise ValueError(f"Extent ({st}, {cnt}) exceeds image bounds ({len(img)} B)")
        out.extend(img[p_off : p_off + take])
        rem -= take
    if rem > 0:
        raise ValueError(f"Fork truncated: missing {rem} of {length} bytes in inline extents")
    return out


def write_fork(
    img: bytearray,
    vol: HFSVolume,
    exts: tuple[tuple[int, int], ...],
    data: bytes | bytearray,
) -> None:
    """Write logical fork bytes back across existing HFS extent descriptors."""
    pos = 0
    rem = len(data)
    for st, cnt in exts:
        if cnt == 0 or rem <= 0:
            break
        take = min(rem, cnt * vol.dr_al_blk_siz)
        p_off = vol.ab_base + st * vol.dr_al_blk_siz
        if p_off < 0 or p_off + take > len(img):
            raise ValueError(f"Extent ({st}, {cnt}) exceeds image bounds ({len(img)} B)")
        img[p_off : p_off + take] = data[pos : pos + take]
        pos += take
        rem -= take
    if rem > 0:
        raise ValueError(f"Cannot write fork: {rem} trailing bytes exceed inline extents")


def _parse_catalog_raw(ct_bytes: bytes | bytearray) -> tuple[dict[int, tuple[int, str]], list[CatalogFileEntry]]:
    """Parse all directory and file records from HFS Catalog B-tree leaf nodes."""
    if len(ct_bytes) < 512 or ct_bytes[8] != 0x01:
        raise ValueError("Invalid Catalog B-tree node 0 header")
    dirs: dict[int, tuple[int, str]] = {}
    raw_files: list[tuple[int, str, int, int, int, int, int, int, int, tuple, tuple]] = []

    for node_idx in range(len(ct_bytes) // 512):
        node = ct_bytes[node_idx * 512 : (node_idx + 1) * 512]
        if node[8] != 0xFF:
            continue
        num_recs = struct.unpack(">H", node[10:12])[0]
        for rec_idx in range(num_recs):
            ro = struct.unpack(">H", node[512 - 2 * (rec_idx + 1) : 512 - 2 * rec_idx])[0]
            klen = node[ro]
            if klen == 0:
                continue
            par_id = struct.unpack(">I", node[ro + 2 : ro + 6])[0]
            nlen = node[ro + 6]
            name = node[ro + 7 : ro + 7 + nlen].decode("mac_roman", errors="replace")
            doff = ro + 1 + klen + ((1 + klen) % 2)
            rec_type = node[doff]
            if rec_type == 1:
                dir_id = struct.unpack(">I", node[doff + 6 : doff + 10])[0]
                dirs[dir_id] = (par_id, name)
            elif rec_type == 2:
                cnid = struct.unpack(">I", node[doff + 20 : doff + 24])[0]
                d_lg, d_py = struct.unpack(">II", node[doff + 26 : doff + 34])
                r_lg, r_py = struct.unpack(">II", node[doff + 36 : doff + 44])
                d_raw = struct.unpack(">6H", node[doff + 74 : doff + 86])
                r_raw = struct.unpack(">6H", node[doff + 86 : doff + 98])
                d_exts = tuple((d_raw[i], d_raw[i + 1]) for i in range(0, 6, 2))
                r_exts = tuple((r_raw[i], r_raw[i + 1]) for i in range(0, 6, 2))
                raw_files.append((par_id, name, cnid, node_idx, ro, doff, d_lg, d_py, r_lg, r_py, d_exts, r_exts))

    entries: list[CatalogFileEntry] = []
    for par_id, name, cnid, node_idx, ro, doff, d_lg, d_py, r_lg, r_py, d_exts, r_exts in raw_files:
        parts = [name]
        cur = par_id
        seen: set[int] = set()
        while cur in dirs and cur not in seen and cur > 1:
            seen.add(cur)
            next_par, dname = dirs[cur]
            parts.append(dname)
            cur = next_par
        entries.append(
            CatalogFileEntry(
                path=":".join(reversed(parts)),
                name=name,
                cnid=cnid,
                par_id=par_id,
                leaf_node=node_idx,
                record_off=ro,
                data_off=doff,
                d_lg_len=d_lg,
                d_py_len=d_py,
                r_lg_len=r_lg,
                r_py_len=r_py,
                d_exts=d_exts,
                r_exts=r_exts,
            )
        )
    return dirs, entries


def _align_btree_to_alblk(tree: bytearray, al_blk_siz: int) -> bytearray:
    """Pad a B-tree file to an exact multiple of al_blk_siz and update bthNNodes/bthFree."""
    rem = len(tree) % al_blk_siz
    if rem == 0:
        return tree
    pad_bytes = al_blk_siz - rem
    if pad_bytes % 512 != 0:
        raise ValueError(f"Alignment padding {pad_bytes} is not a multiple of 512-byte B-tree nodes")
    added_nodes = pad_bytes // 512
    bth_nnodes, bth_free = struct.unpack_from(">II", tree, 36)
    new_nnodes = bth_nnodes + added_nodes
    if new_nnodes > 2048:
        raise ValueError(f"B-tree padded node count {new_nnodes} exceeds header map capacity (2048)")
    out = bytearray(tree) + bytearray(pad_bytes)
    struct.pack_into(">II", out, 36, new_nnodes, bth_free + added_nodes)
    return out


def expand_hfs_volume(
    img: bytearray,
    target_mb: int,
    new_al_blk_siz: int = 4096,
) -> tuple[bytearray, dict]:
    """
    Expand an APM + classic HFS volume to target_mb MiB using allocation blocks of new_al_blk_siz.

    Preserves Apple_MacOSPrep, HFS boot blocks, CNIDs, MDB finder blessings, and Extents/Catalog
    B-trees without invoking hcopy, while repacking all file forks contiguously.
    """
    vol = parse_hfs_volume(img)
    if new_al_blk_siz < 512 or (new_al_blk_siz & (new_al_blk_siz - 1)) != 0:
        raise ValueError(f"Invalid target allocation block size {new_al_blk_siz}")

    xt_bytes = _align_btree_to_alblk(read_fork(img, vol, vol.xt_exts, vol.xt_fl_sz), new_al_blk_siz)
    if len(xt_bytes) < 512 or xt_bytes[8] != 0x01:
        raise ValueError("Invalid Extents Overflow B-tree header node")
    xt_nrecs = struct.unpack(">I", xt_bytes[20:24])[0]
    if xt_nrecs != 0:
        raise ValueError(f"Extents Overflow B-tree is non-empty ({xt_nrecs} records); cannot lossless-repack without overflow split")

    ct_bytes = _align_btree_to_alblk(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz), new_al_blk_siz)
    _, files = _parse_catalog_raw(ct_bytes)

    new_total_secs = (target_mb * 1024 * 1024) // 512 if target_mb >= 1 else len(img) // 512
    new_part_secs = new_total_secs - vol.hfs_start_sec
    secs_per_blk = new_al_blk_siz // 512
    # Reserve at least 3 leading sectors (boot0, boot1, MDB) + VBM + 2 trailing sectors (AltMDB, zero).
    est_blks = max(1, (new_part_secs - 6) // secs_per_blk)
    vbm_secs = max(1, math.ceil(est_blks / 4096))
    new_al_bl_st = 3 + vbm_secs
    avail_secs = new_part_secs - new_al_bl_st - 2
    new_nm_al_blks = avail_secs // secs_per_blk
    if new_nm_al_blks > 65535:
        raise ValueError(
            f"Target {target_mb} MiB with {new_al_blk_siz} B blocks yields {new_nm_al_blks} alloc blocks (> 65535 classic HFS limit)"
        )
    if new_nm_al_blks > vbm_secs * 4096:
        vbm_secs = math.ceil(new_nm_al_blks / 4096)
        new_al_bl_st = 3 + vbm_secs
        new_nm_al_blks = (new_part_secs - new_al_bl_st - 2) // secs_per_blk

    new_img = bytearray(new_total_secs * 512)
    # Copy DDM + APM + any Apple_MacOSPrep partitions preceding Apple_HFS
    new_img[0 : vol.hfs_base] = img[0 : vol.hfs_base]
    # Update DDM sbBlkCount and Apple_HFS PM entry
    struct.pack_into(">I", new_img, 4, new_total_secs)
    pm_off = vol.hfs_pm_idx * 512
    struct.pack_into(">I", new_img, pm_off + 12, new_part_secs)
    struct.pack_into(">I", new_img, pm_off + 84, new_part_secs)

    # Copy boot blocks (sectors 0..1 of Apple_HFS)
    new_img[vol.hfs_base : vol.hfs_base + 1024] = img[vol.hfs_base : vol.hfs_base + 1024]

    new_ab_base = vol.hfs_base + new_al_bl_st * 512
    next_blk = 0

    def alloc_and_write(payload: bytes | bytearray) -> tuple[int, int, int]:
        nonlocal next_blk
        if len(payload) == 0:
            return 0, 0, 0
        cnt = math.ceil(len(payload) / new_al_blk_siz)
        if next_blk + cnt > new_nm_al_blks:
            raise ValueError(f"Expanded HFS volume ran out of space at block {next_blk + cnt} > {new_nm_al_blks}")
        start = next_blk
        dst_off = new_ab_base + start * new_al_blk_siz
        new_img[dst_off : dst_off + len(payload)] = payload
        next_blk += cnt
        return start, cnt, cnt * new_al_blk_siz

    xt_st, xt_cnt, _ = alloc_and_write(xt_bytes)
    ct_st, ct_cnt, _ = alloc_and_write(b"\x00" * len(ct_bytes))

    repacked_files = 0
    for f in files:
        d_payload = read_fork(img, vol, f.d_exts, f.d_lg_len) if f.d_lg_len > 0 else b""
        r_payload = read_fork(img, vol, f.r_exts, f.r_lg_len) if f.r_lg_len > 0 else b""
        d_st, d_cnt, d_py = alloc_and_write(d_payload)
        r_st, r_cnt, r_py = alloc_and_write(r_payload)

        rec_base = f.leaf_node * 512 + f.data_off
        struct.pack_into(">I", ct_bytes, rec_base + 30, d_py)
        struct.pack_into(">I", ct_bytes, rec_base + 40, r_py)
        struct.pack_into(">6H", ct_bytes, rec_base + 74, d_st, d_cnt, 0, 0, 0, 0)
        struct.pack_into(">6H", ct_bytes, rec_base + 86, r_st, r_cnt, 0, 0, 0, 0)
        repacked_files += 1

    ct_dst = new_ab_base + ct_st * new_al_blk_siz
    new_img[ct_dst : ct_dst + len(ct_bytes)] = ct_bytes

    # Write Volume Bitmap (MSB-first bit order per classic HFS spec)
    vbm_off = vol.hfs_base + 3 * 512
    for b in range(next_blk):
        new_img[vbm_off + (b >> 3)] |= 0x80 >> (b & 7)

    # Update MDB + AltMDB
    mdb = bytearray(vol.mdb_bytes)
    free_bks = new_nm_al_blks - next_blk
    struct.pack_into(">H", mdb, 14, 3)  # drVBMSt
    struct.pack_into(">H", mdb, 16, next_blk % new_nm_al_blks)  # drAllocPtr
    struct.pack_into(">H", mdb, 18, new_nm_al_blks)  # drNmAlBlks
    struct.pack_into(">I", mdb, 20, new_al_blk_siz)  # drAlBlkSiz
    struct.pack_into(">I", mdb, 24, min(0x7FFFFFFF, new_al_blk_siz * 4))  # drClpSiz
    struct.pack_into(">H", mdb, 28, new_al_bl_st)  # drAlBlSt
    struct.pack_into(">H", mdb, 34, free_bks)  # drFreeBks
    struct.pack_into(">I", mdb, 74, len(xt_bytes))
    struct.pack_into(">I", mdb, 78, len(ct_bytes))
    struct.pack_into(">I", mdb, 130, len(xt_bytes))
    struct.pack_into(">6H", mdb, 134, xt_st, xt_cnt, 0, 0, 0, 0)
    struct.pack_into(">I", mdb, 146, len(ct_bytes))
    struct.pack_into(">6H", mdb, 150, ct_st, ct_cnt, 0, 0, 0, 0)

    new_img[vol.hfs_base + 1024 : vol.hfs_base + 1024 + 162] = mdb
    alt_mdb_off = vol.hfs_base + (new_part_secs - 2) * 512
    new_img[alt_mdb_off : alt_mdb_off + 162] = mdb

    info = {
        "old_size_bytes": len(img),
        "new_size_bytes": len(new_img),
        "old_al_blk_siz": vol.dr_al_blk_siz,
        "new_al_blk_siz": new_al_blk_siz,
        "new_nm_al_blks": new_nm_al_blks,
        "used_al_blks": next_blk,
        "free_al_blks": free_bks,
        "free_bytes": free_bks * new_al_blk_siz,
        "repacked_files": repacked_files,
    }
    return new_img, info


def _find_catalog_file(files: list[CatalogFileEntry], suffix: str) -> CatalogFileEntry:
    """Resolve an HFS file uniquely by path suffix (e.g. 'System Libraries:Quickdraw')."""
    matches = [f for f in files if f.path.endswith(suffix)]
    if len(matches) != 1:
        raise ValueError(f"Expected 1 HFS file ending in {suffix!r}, found {len(matches)}: {[m.path for m in matches]}")
    return matches[0]


def _patch_unique_bytes(buf: bytearray, label: str, before: bytes, after: bytes) -> int:
    """Verify unique pre-patch sequence in a fork buffer and replace it once."""
    if len(before) != len(after):
        raise ValueError(f"{label}: replacement length mismatch ({len(before)} != {len(after)})")
    cnt = buf.count(before)
    if cnt != 1:
        raise ValueError(f"{label}: expected 1 occurrence of {before.hex()}, found {cnt}")
    off = buf.index(before)
    buf[off : off + len(after)] = after
    return off


def _patch_mem_allocator_globals(buf: bytearray) -> dict:
    """Expand MemAllocatorGlobals sec[0] totalSize and exported spaces from 4x256 KB to 4x1 MB."""
    if buf[:12] != b"Joy!peffpwpc":
        raise ValueError("MemAllocatorGlobals missing Joy!peffpwpc magic")
    sec_cnt = struct.unpack(">H", buf[32:34])[0]
    if sec_cnt < 2:
        raise ValueError(f"MemAllocatorGlobals expected >=2 PEF sections, got {sec_cnt}")

    sec0_total = struct.unpack(">I", buf[48:52])[0]
    if sec0_total != 0x00100008:
        raise ValueError(f"MemAllocatorGlobals sec[0].totalSize={sec0_total:#x}, expected 0x100008")
    struct.pack_into(">I", buf, 48, 0x00400008)

    loader_off = struct.unpack(">I", buf[88:92])[0]
    str_off, eh_off, eh_p, exp_c = struct.unpack(">IIII", buf[loader_off + 40 : loader_off + 56])
    str_base = loader_off + str_off
    exp_sym_base = loader_off + eh_off + (1 << eh_p) * 4 + exp_c * 4

    expected_remaps = {
        "ggDefaultGlobalSysAllocator": (0x00000000, 0x00000000),
        "ggKernelResidentBigBlockSpace": (0x00000008, 0x00000008),
        "ggKernelResidentPageSpace": (0x00040008, 0x00100008),
        "ggResidentBigBlockSpace": (0x00080008, 0x00200008),
        "ggResidentPageSpace": (0x000C0008, 0x00300008),
    }
    updated = {}
    for i in range(exp_c):
        eo = exp_sym_base + i * 10
        cls_name, sym_val = struct.unpack(">II", buf[eo : eo + 8])
        noff = cls_name & 0xFFFFFF
        # Null or next non-ident terminator
        name_slice = buf[str_base + noff : str_base + noff + 64]
        name = name_slice.split(b"\x00", 1)[0].decode("ascii", errors="replace")
        # Exported strings in MemAllocatorGlobals are length/adjacent packed with gg prefixes; match known keys
        matched_key = next((k for k in expected_remaps if name.startswith(k)), None)
        if matched_key is None:
            raise ValueError(f"Unexpected export symbol prefix in MemAllocatorGlobals: {name!r}")
        exp_old, exp_new = expected_remaps[matched_key]
        if sym_val != exp_old:
            raise ValueError(f"MemAllocatorGlobals {matched_key}: got {sym_val:#x}, expected {exp_old:#x}")
        struct.pack_into(">I", buf, eo + 4, exp_new)
        updated[matched_key] = f"{exp_old:#x}->{exp_new:#x}"

    return {"sec0_totalSize": "0x100008->0x400008", "exports": updated}


def _patch_mem_allocators(buf: bytearray) -> list[str]:
    """Rewrite all 5 `lis rX, 4` (256 KB) immediate chunk bounds in MemAllocators code section to 1 MB."""
    if buf[:12] != b"Joy!peffpwpc":
        raise ValueError("MemAllocators missing Joy!peffpwpc magic")
    sec0_unpacked, _, sec0_off = struct.unpack(">III", buf[52:64])
    hits = []
    for off in range(sec0_off, sec0_off + sec0_unpacked, 4):
        word = struct.unpack(">I", buf[off : off + 4])[0]
        if (word & 0xFC1FFFFF) == 0x3C000004:
            new_word = (word & 0xFFFF0000) | 0x0010
            struct.pack_into(">I", buf, off, new_word)
            hits.append(f"+{off:#x}:{word:08x}->{new_word:08x}")
    if len(hits) != 5:
        raise ValueError(f"Expected 5 `lis rX, 4` instructions in MemAllocators sec[0], found {len(hits)}: {hits}")
    return hits


def apply_b2s_patches(img: bytearray, perm_pool_2mb: bool = True) -> list[dict]:
    """Apply B2-S baseline + F-01/F-02/F-04/F-05/F-06 binary patches by HFS Catalog path."""
    vol = parse_hfs_volume(img)
    ct_bytes = read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    _, files = _parse_catalog_raw(ct_bytes)
    applied: list[dict] = []

    def patch_file(suffix: str, specs: list[tuple[str, bytes, bytes]]) -> None:
        entry = _find_catalog_file(files, suffix)
        buf = read_fork(img, vol, entry.d_exts, entry.d_lg_len)
        for pid, before, after in specs:
            off = _patch_unique_bytes(buf, f"{pid} ({entry.path})", before, after)
            applied.append({"id": pid, "file": entry.path, "fork_off": f"{off:#x}", "len": len(after)})
        write_fork(img, vol, entry.d_exts, buf)

    # Baseline: TimeManager.c:323 RmvTime DebugStr bypass
    patch_file(
        ":System Libraries:Timer",
        [(
            "BASE-TimeManager-323",
            bytes.fromhex("80e2ffe830a702a830c702c0310702c8"),
            bytes.fromhex("4800011c30a702a830c702c0310702c8"),
        )],
    )

    # Baseline: OpenTptAppleTalkLib TeardownATConfig non-fatal ";dprintf" ("gConfigor is not NULL") bypass
    patch_file(
        ":System Libraries:OpenTptAppleTalkLib",
        [(
            "BASE-OpenTptATalk-TeardownATConfig",
            bytes.fromhex("2c870000418600188062ffe43083000c48001ab98041001448000af4"),
            bytes.fromhex("2c870000418600188062ffe43083000c600000008041001448000af4"),
        )],
    )

    # Baseline: Mac OS Loader initializePermanentPool 64 KB -> 2 MB (skipped on Gossamer where it overflows kernel stacks)
    if perm_pool_2mb:
        loader_old = bytes.fromhex(
            "3c80000138a010004bffe24990610038"
            "3c8000017c8466707c84019480a2fed8"
            "9085000038c2423480e6000090e1003c"
            "3d00000139200004"
        )
        loader_new = bytes.fromhex(
            "3c80002038a010004bffe24990610038"
            "3c8000207c8466707c84019480a2fed8"
            "9085000038c2423480e6000090e1003c"
            "3d00002039200004"
        )
        patch_file(
            ":Mac OS Folder:Mac OS Loader",
            [
                ("BASE-PermPool-Init", loader_old, loader_new),
                ("BASE-PermPool-NewSysPool", bytes.fromhex("3c8000013ca0000138e00040"), bytes.fromhex("3c8000203ca0002038e00040")),
            ],
        )

    # Baseline: MemAllocatorGlobals 4x1 MB BSS + export offsets
    mag_entry = _find_catalog_file(files, ":System Libraries:MemAllocatorGlobals")
    mag_buf = read_fork(img, vol, mag_entry.d_exts, mag_entry.d_lg_len)
    mag_info = _patch_mem_allocator_globals(mag_buf)
    write_fork(img, vol, mag_entry.d_exts, mag_buf)
    applied.append({"id": "BASE-MemAllocatorGlobals", "file": mag_entry.path, "detail": mag_info})

    # Baseline: MemAllocators 1 MB chunk limits
    ma_entry = _find_catalog_file(files, ":System Libraries:MemAllocators")
    ma_buf = read_fork(img, vol, ma_entry.d_exts, ma_entry.d_lg_len)
    ma_hits = _patch_mem_allocators(ma_buf)
    write_fork(img, vol, ma_entry.d_exts, ma_buf)
    applied.append({"id": "BASE-MemAllocators", "file": ma_entry.path, "sites": ma_hits})

    # F-01: QuickDraw _eDisposePixPat NULL guard (Ports.c:1561)
    patch_file(
        ":System Libraries:Quickdraw",
        [(
            "F-01",
            bytes.fromhex("80610068280300004182000848000034"),
            bytes.fromhex("8061006828030000418202fc48000034"),
        )],
    )

    # F-02 + B2 Finder debug-assert guards (7x List.cp, 3x FSObject.cp, Copy.cp:1463)
    if str(TOOLS_RE_DIR) not in sys.path:
        sys.path.insert(0, str(TOOLS_RE_DIR))
    import patch_finder_fsobj_save as _fsobj
    import patch_finder_list_loops as _list_loops

    finder_specs: list[tuple[str, bytes, bytes]] = [
        (
            "F-02",
            bytes.fromhex("80030028280000004182001c80630028"),
            bytes.fromhex("80630028546000174081001c60000000"),
        ),
        (
            "B2-Finder-Copy-1463",
            bytes.fromhex("28170000408200147f83e378388005b74bf4c6bd"),
            bytes.fromhex("28170000480000147f83e378388005b74bf4c6bd"),
        ),
    ]
    for _code_off, _file_off, name, pat, rel_off, orig_w, new_w in _list_loops.PATCHES + _fsobj.PATCHES:
        assert pat[rel_off : rel_off + len(orig_w)] == orig_w
        patched_pat = pat[:rel_off] + new_w + pat[rel_off + len(orig_w) :]
        finder_specs.append((f"B2-Finder-{name.split('(')[-1].rstrip(')').replace(' ', '_')}", pat, patched_pat))
    patch_file(":Mac OS Folder:Finder", finder_specs)

    # F-04: WindowReference.c:328 Hop 1 (WindowRefToWindowData: NULL/-1/IsValid) + Hop 2 (_eGetWindowCollectionItem)
    patch_file(
        ":System Libraries:Windows:Windows",
        [
            (
                "F-04a-null-neg1",
                bytes.fromhex("28030000418200188081005838a0ffff7c84284041860008"),
                bytes.fromhex("28030000418200808081005838a0ffff7c84284041860070"),
            ),
            (
                "F-04a",
                bytes.fromhex("2c0300004082000c8061003848000018"),
                bytes.fromhex("2c0300004082001c8061003848000018"),
            ),
            (
                "F-04b",
                bytes.fromhex("8081003828040000418200084800004438c2203c30a60938"),
                bytes.fromhex("80810038280400004182003c4800004438c2203c30a60938"),
            ),
        ],
    )

    # F-05: VolumeCache::Synchronize (TVolume.cp:757) across both linked clients
    patch_file(
        ":System Libraries:IconServer",
        [(
            "F-05-IconServer",
            bytes.fromhex("88c5001f2f860000409e003c"),
            bytes.fromhex("88c5001f2f8600004800003c"),
        )],
    )
    patch_file(
        ":System Libraries:Navigation",
        [(
            "F-05-Navigation",
            bytes.fromhex("88c5001f2f860000409e003c"),
            bytes.fromhex("88c5001f2f8600004800003c"),
        )],
    )

    # F-06: DialogsAuxInfo.c:372 GetDialogItemPtr <= 0 guard
    patch_file(
        ":System Libraries:Dialogs",
        [(
            "F-06",
            bytes.fromhex("a083003a2c0400004081000848000034"),
            bytes.fromhex("a083003a2c0400004800003848000034"),
        )],
    )

    # F-23: WindowNudging.c:685 — DefaultNudgeWindowHandler (Windows code+0x12b94) calls
    # GetProcessInformation with an uninitialised ProcessInfoRec at r1+0x48; Processes'
    # _eGetProcessInformation returns paramErr (-50) unless processInfoLength == 0x3c. Initialise
    # processInfoLength = 0x3c, processName = nil, processAppSpec = nil exactly as SetupContextLayer
    # (code+0xb8c) does. Room comes from folding the 0x38/0x39 byte stores into one sth, dropping a
    # redundant reload/branch pair and folding addi+addic in the line-680 assert setup (all asserts kept).
    # Rewrites code+0x12bb4..0x12beb; code+0x12bec.. is unchanged.
    patch_file(
        ":System Libraries:Windows:Windows",
        [(
            "F-23a-DefaultNudgeWindowHandler-ProcessInfoRec",
            bytes.fromhex(
                "386000009861003838800001988100393861003c4800e69980410014"
                "90610044808100442c040000408200084800003c38c2552c30a607e4"
            ),
            bytes.fromhex(
                "38000001b00100383800003c90010048380000009001004c90010080"
                "3861003c4800e68d80410014906100442c0300004182003838a25d10"
            ),
        )],
    )

    # F-23b: WindowNudging.c:708 — both nudge senders (SendNudgeWindowEvent, NudgeWindowRangeInOtherContext)
    # put keys 'brgn' and 'obnd' as typeRegionClass 'rgnc', but both receivers (DefaultNudgeWindowHandler,
    # NudgeWindowRangeInContextHandler) ask AEGetParamPtr for typeType 'type', which has no coercion and
    # fails. Request 'rgnc' instead: `li r5,0x7065; addis r5,r5,0x7479` -> `li r5,0x6e63; addis r5,r5,0x7267`
    # at code+0x11dec/0x11e64 (NudgeWindowRangeInContextHandler) and code+0x12d20/0x12d98 (Default...).
    # The leading `addi r9,r1,..; li/addis r4 (key)` bytes make each pattern unique.
    _f23b = [
        ("F-23b-NWRICHandler-brgn", "392100403880676e3c846272"),
        ("F-23b-NWRICHandler-obnd", "3921004038806e643c846f62"),
        ("F-23b-DefaultNudge-brgn", "392100903880676e3c846272"),
        ("F-23b-DefaultNudge-obnd", "3921009038806e643c846f62"),
    ]
    patch_file(
        ":System Libraries:Windows:Windows",
        [
            (pid, bytes.fromhex(pre + "38a070653ca57479"), bytes.fromhex(pre + "38a06e633ca57267"))
            for pid, pre in _f23b
        ],
    )

    return applied


def _apply_gossamer_prepatches(src: Path, work_dst: Path) -> list[str]:
    """Delegate Gossamer F-11..F-21 patching to tools/boot/gossamer_f11_f12_llnub_probe.py."""
    if str(TOOLS_BOOT_DIR) not in sys.path:
        sys.path.insert(0, str(TOOLS_BOOT_DIR))
    import gossamer_f11_f12_llnub_probe as gp

    return gp.apply_patches_non_destructive(
        src,
        work_dst,
        patch_f11=True,
        patch_f12=True,
        patch_f13a=True,
        patch_f13b=True,
        patch_f15a=True,
        patch_f20=True,
        patch_f21=True,
        target="winref",
    )


def _current_finder_menu_title(img: bytearray, pfm) -> str:
    """Read the Finder's current milestone menu title (fmnu 512) from an image buffer."""
    vol = parse_hfs_volume(img)
    _, files = _parse_catalog_raw(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    finder = _find_catalog_file(files, pfm.FINDER_PATH_SUFFIX)
    return pfm.read_finder_title(read_fork(img, vol, finder.r_exts, finder.r_lg_len))


def build_golden_image(
    src: Path,
    dst: Path | None,
    in_place: bool = False,
    expand_mb: int = 256,
    gossamer: bool = False,
    perm_pool_2mb: bool | None = None,
    finder_menu_title: str | None = None,
) -> dict:
    """Non-destructively construct a B2-S (or Gossamer B2-S) Copland golden disk image."""
    src_res = src.resolve()
    if perm_pool_2mb is None:
        perm_pool_2mb = False
    if dst is None:
        if not in_place:
            raise ValueError("Refusing in-place write without --in-place or distinct --out path (Rule 15)")
        dst_res = src_res
    else:
        dst_res = dst.resolve()
        if dst_res == src_res and not in_place:
            raise ValueError("Refusing src == dst write without explicit --in-place (Rule 15)")

    src_sha256 = hashlib.sha256(src_res.read_bytes()).hexdigest()
    gossamer_notes: list[str] = []

    with tempfile.TemporaryDirectory(prefix="b2s_golden_") as td:
        work_path = Path(td) / "stage.img"
        if gossamer:
            gossamer_notes = _apply_gossamer_prepatches(src_res, work_path)
            img = bytearray(work_path.read_bytes())
        else:
            shutil.copy2(src_res, work_path)
            img = bytearray(work_path.read_bytes())

    expand_info = None
    if expand_mb > 0:
        img, expand_info = expand_hfs_volume(img, target_mb=expand_mb, new_al_blk_siz=4096)

    b2s_notes = apply_b2s_patches(img, perm_pool_2mb=perm_pool_2mb)

    menu_title_note = None
    if finder_menu_title is not None:
        # Milestone codename shown as a Finder menu title (fmnu 512/518), e.g. Beta B3 "Piedmont"
        sys.path.insert(0, str(REPO_ROOT / "tools/reverse-engineering"))
        import patch_finder_menu_title as pfm  # noqa: E402

        rsrc_title = _current_finder_menu_title(img, pfm)
        menu_title_note = pfm.rename_in_image(img, rsrc_title, finder_menu_title)

    dst_res.parent.mkdir(parents=True, exist_ok=True)
    dst_res.write_bytes(bytes(img))
    dst_sha256 = hashlib.sha256(img).hexdigest()

    return {
        "src": str(src_res),
        "src_sha256": src_sha256,
        "dst": str(dst_res),
        "dst_sha256": dst_sha256,
        "gossamer": gossamer,
        "perm_pool_2mb": perm_pool_2mb,
        "gossamer_patches": gossamer_notes,
        "expand": expand_info,
        "b2s_patches": b2s_notes,
        "finder_menu_title": menu_title_note,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build Copland D11E4 B2-S (& Gossamer) golden image")
    parser.add_argument("--src", required=True, type=Path, help="Source B2 disk image")
    parser.add_argument("--out", type=Path, default=None, help="Output golden image path (Rule 15 safe)")
    parser.add_argument("--in-place", action="store_true", help="Explicitly allow modifying --src in place")
    parser.add_argument("--expand-mb", type=int, default=256, help="Expand APM/HFS volume to N MiB (0 to skip)")
    parser.add_argument("--gossamer", action="store_true", help="Also apply Beige G3 F-11..F-21 patches before expansion")
    parser.add_argument(
        "--perm-pool-2mb",
        dest="perm_pool_2mb",
        action="store_true",
        default=None,
        help="Force Mac OS Loader 2 MB permanent pool patch (default on pm7500, off on --gossamer)",
    )
    parser.add_argument(
        "--no-perm-pool-2mb",
        dest="perm_pool_2mb",
        action="store_false",
        help="Keep original 64 KB Mac OS Loader permanent pool",
    )
    parser.add_argument(
        "--finder-menu-title",
        default=None,
        help="Rename the Finder milestone menu title (fmnu 512/518), e.g. 'Piedmont' for Beta B3",
    )
    parser.add_argument("--json-report", type=Path, default=None, help="Optional path to write JSON build report")
    args = parser.parse_args(argv)

    summary = build_golden_image(
        src=args.src,
        dst=args.out,
        in_place=args.in_place,
        expand_mb=args.expand_mb,
        gossamer=args.gossamer,
        perm_pool_2mb=args.perm_pool_2mb,
        finder_menu_title=args.finder_menu_title,
    )
    if args.json_report is not None:
        args.json_report.parent.mkdir(parents=True, exist_ok=True)
        args.json_report.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
