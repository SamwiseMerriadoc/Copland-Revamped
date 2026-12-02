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
       - F-24q QuickDraw InitializeCursors NULL store onto 68K vectors 2/3 (System Libraries:Quickdraw)
       - F-24f (with --blue-box-68k-vectors) ProcessServer 'obit' gets interaction level 'alwi' -> Finder alert
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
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

    # F-24q: QuickDraw InitializeCursors (code+0x5f21c) stores Fixed 10.0 to CG[1]+8 and CG[1]+0xC
    # (CG = cursor globals at ExpandMem+0x1E0) one call before AllocCursor/vAllocCrsr allocates CG[1]
    # (NewPtrClear(0x46)). CG[1] is still NULL, so both stores land on 68K vectors 2/3 (bus/address
    # error) as 0x000A0000 -- the corrupt vectors behind F-24. The real record is allocated zero-filled
    # afterwards, so removing the two stores keeps the cursor record exactly as it has always been and
    # leaves the vectors alone. `stw r6,8(r4)` / `stw r5,12(r8)` -> nop (code+0x5f5bc / +0x5f5cc).
    patch_file(
        ":System Libraries:Quickdraw",
        [(
            "F-24q-InitializeCursors-NULL-store",
            bytes.fromhex("8061005c8083000438a0000a54a6801e90c4000880e1005c8107000454a5801e90a8000c"),
            bytes.fromhex("8061005c8083000438a0000a54a6801e6000000080e1005c8107000454a5801e60000000"),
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


# ---------------------------------------------------------------------------------------------------
# F-24 R1: Blue Box 68K exception vectors (owner-approved 2026-12-01, "new library" approach).
# The project-built library 68kExceptionVectors (source/copland/system/blue_box_68k_exception_vectors.c)
# installs handlers for 68K vectors 2-9 from its CFM init routine. It is loaded because 68kEnvironment
# gains one *weak* import-library entry with no imported symbols; CFM prepares (and initializes)
# every listed library before the importer's own init. Apple's code is otherwise unchanged.
# ---------------------------------------------------------------------------------------------------
BLUE_BOX_VECTORS_LIB = "68kExceptionVectors"
SIXTYEIGHTK_ENV_PATH = ":System Libraries:68kEnvironment:68kEnvironment"
PEF_WEAK_IMPORT_LIB = 0x40          # kPEFWeakImportLibMask


def pef_add_weak_import_library(pef: bytes, lib_name: str) -> bytes:
    """Append a weak import-library entry (no symbols) to a PEF container's loader section.

    The loader section must be the last section in the container. Imported-symbol indices, relocations
    and existing string offsets are unchanged; the relocation, string and export-hash offsets move by
    the 24-byte library entry, and the library name is appended to the loader string table.
    """
    if pef[:8] != b"Joy!peff" or pef[8:12] != b"pwpc":
        raise ValueError("not a PowerPC PEF container")
    nsec = struct.unpack(">H", pef[32:34])[0]
    loader_idx = None
    for i in range(nsec):
        h = pef[40 + 28 * i : 68 + 28 * i]
        if h[24] == 4:
            loader_idx = i
    if loader_idx is None:
        raise ValueError("PEF has no loader section")
    lh_off = 40 + 28 * loader_idx
    total, unpacked, packed, coff = struct.unpack(">IIII", pef[lh_off + 8 : lh_off + 24])
    if coff + packed != len(pef):
        raise ValueError("loader section is not the last section in the container")
    ld = bytearray(pef[coff : coff + packed])
    (main_s, main_o, init_s, init_o, term_s, term_o, nlibs, nsyms, nrelsec, reloc_off, str_off, hash_off,
     hash_pow, nexp) = struct.unpack(">iIiIiIIIIIIIII", ld[:56])
    for k in range(nlibs):
        name_off = struct.unpack(">I", ld[56 + 24 * k : 60 + 24 * k])[0]
        end = ld.index(0, str_off + name_off)
        if ld[str_off + name_off : end].decode("mac_roman") == lib_name:
            raise ValueError(f"{lib_name} is already an import library")
    name = lib_name.encode("mac_roman") + b"\0"
    name += b"\0" * ((-len(name)) % 4)
    new_name_off = hash_off - str_off
    entry = struct.pack(">IIIIIBBH", new_name_off, 0, 0, 0, nsyms, PEF_WEAK_IMPORT_LIB, 0, 0)
    libs_end = 56 + 24 * nlibs
    new = bytearray()
    new += struct.pack(">iIiIiIIIIIIIII", main_s, main_o, init_s, init_o, term_s, term_o, nlibs + 1, nsyms,
                       nrelsec, reloc_off + 24, str_off + 24, hash_off + 24 + len(name), hash_pow, nexp)
    new += ld[56:libs_end] + entry + ld[libs_end:hash_off] + name + ld[hash_off:]
    out = bytearray(pef[:coff]) + new
    struct.pack_into(">III", out, lh_off + 8, len(new), len(new), len(new))
    return bytes(out)


def library_cfrg(template_cfrg: bytes, lib_name: str) -> bytes:
    """Clone a single-member import-library 'cfrg' 0 (e.g. 68kEnvironment's) under a new member name."""
    if len(template_cfrg) < 32 + 43 or struct.unpack(">I", template_cfrg[28:32])[0] != 1:
        raise ValueError("expected a one-member cfrg resource")
    member = bytearray(template_cfrg[32 : 32 + 42])
    name = lib_name.encode("mac_roman")
    size = 42 + 1 + len(name)
    size += (-size) % 4
    struct.pack_into(">H", member, 40, size)
    body = bytes(member) + bytes([len(name)]) + name
    return template_cfrg[:32] + body + b"\0" * (size - len(body))


def _resource_fork_single(rtype: bytes, rid: int, body: bytes) -> bytes:
    """Minimal resource fork holding one resource (same layout tools/packaging/make_cfm_app.py writes)."""
    data = struct.pack(">I", len(body)) + body
    map_ = bytearray(16 + 4 + 2 + 2 + 2 + 2)
    tlist = struct.pack(">H4sHH", 0, rtype, 0, 2 + 8)
    ref = struct.pack(">hHI4x", rid, 0xFFFF, 0)
    map_ += tlist + ref
    struct.pack_into(">HH", map_, 24, 28, len(map_))
    hdr = struct.pack(">IIII", 256, 256 + len(data), len(data), len(map_))
    map_[:16] = hdr
    return hdr + bytes(240) + data + bytes(map_)


def _macbinary(name: str, ftype: bytes, creator: bytes, data: bytes, rsrc: bytes, crdat: int, mddat: int) -> bytes:
    h = bytearray(128)
    nb = name.encode("mac_roman")
    h[1] = len(nb)
    h[2 : 2 + len(nb)] = nb
    h[65:69] = ftype
    h[69:73] = creator
    struct.pack_into(">IIII", h, 83, len(data), len(rsrc), crdat, mddat)
    h[122] = h[123] = 129
    crc = 0
    for b in h[:124]:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    struct.pack_into(">H", h, 124, crc)
    pad = lambda b: b + bytes((-len(b)) % 128)  # noqa: E731
    return bytes(h) + pad(data) + pad(rsrc)


def install_blue_box_68k_vectors(img: bytearray, vectors_pef: bytes) -> dict:
    """Part 1 (in the image buffer): add the weak import to 68kEnvironment's data fork, in place."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    env = _find_catalog_file(files, SIXTYEIGHTK_ENV_PATH)
    old = read_fork(img, vol, env.d_exts, env.d_lg_len)
    new = pef_add_weak_import_library(bytes(old), BLUE_BOX_VECTORS_LIB)
    if len(new) > env.d_py_len:
        raise ValueError(f"68kEnvironment grows to {len(new)} B, beyond its {env.d_py_len} B allocation")
    write_fork(img, vol, env.d_exts, new + bytes(env.d_py_len - len(new)))
    rec = env.leaf_node * 512 + env.data_off
    struct.pack_into(">I", ct, rec + 26, len(new))          # filLgLen (data fork)
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "F-24-R1-68kEnvironment-weak-import", "file": env.path, "old_size": len(old),
            "new_size": len(new), "lib": BLUE_BOX_VECTORS_LIB,
            "sha256": hashlib.sha256(new).hexdigest()}


def add_blue_box_68k_vectors_file(image: Path, vectors_pef: bytes) -> dict:
    """Part 2 (on the written output image, never the source): add the 68kExceptionVectors file to the
    68kEnvironment folder with hfsutils, then restore the timestamps hfsutils sets from the clock (MDB
    drLsMod in the primary and alternate MDB, and the folder's dirMdDat) so builds stay bit-reproducible."""
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    ct = read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    dirs, files = _parse_catalog_raw(ct)
    env = _find_catalog_file(files, SIXTYEIGHTK_ENV_PATH)
    rsrc = read_fork(img, vol, env.r_exts, env.r_lg_len)
    do, mo = struct.unpack(">II", rsrc[0:8])
    m = rsrc[mo:]
    tl = struct.unpack(">H", m[24:26])[0]
    t = m[tl:]
    cfrg_tmpl = None
    for i in range(struct.unpack(">H", t[0:2])[0] + 1):
        ty, cnt, ro = struct.unpack(">4sHH", t[2 + 8 * i : 10 + 8 * i])
        if ty == b"cfrg":
            rid, _, ao = struct.unpack(">hHI", t[ro : ro + 8])
            doff = ao & 0xFFFFFF
            ln = struct.unpack(">I", rsrc[do + doff : do + doff + 4])[0]
            cfrg_tmpl = rsrc[do + doff + 4 : do + doff + 4 + ln]
    if cfrg_tmpl is None:
        raise ValueError("68kEnvironment has no cfrg resource")
    rec = env.leaf_node * 512 + env.data_off
    cr_dat, md_dat = struct.unpack(">II", ct[rec + 44 : rec + 52])   # filCrDat / filMdDat
    folder_id = env.par_id
    mb = _macbinary(BLUE_BOX_VECTORS_LIB, b"shlb", b"maxx", vectors_pef,
                    _resource_fork_single(b"cfrg", 0, library_cfrg(cfrg_tmpl, BLUE_BOX_VECTORS_LIB)), cr_dat, md_dat)
    folder_rec = None
    for node_idx in range(len(ct) // 512):
        node = ct[node_idx * 512 : (node_idx + 1) * 512]
        if node[8] != 0xFF:
            continue
        for ri in range(struct.unpack(">H", node[10:12])[0]):
            ro = struct.unpack(">H", node[512 - 2 * (ri + 1) : 512 - 2 * ri])[0]
            klen = node[ro]
            if klen == 0:
                continue
            doff = ro + 1 + klen + ((1 + klen) % 2)
            if node[doff] == 1 and struct.unpack(">I", node[doff + 6 : doff + 10])[0] == folder_id:
                folder_rec = (node_idx, doff)
    if folder_rec is None:
        raise ValueError("68kEnvironment folder record not found")
    folder_md = struct.unpack(">I", ct[folder_rec[0] * 512 + folder_rec[1] + 14 : folder_rec[0] * 512 + folder_rec[1] + 18])[0]
    mdb_off = vol.hfs_base + 1024
    alt_off = vol.hfs_base + vol.hfs_part_secs * 512 - 1024
    ls_mod = img[mdb_off + 6 : mdb_off + 10]
    with tempfile.TemporaryDirectory(prefix="bbvec_") as home:
        env_vars = dict(os.environ, HOME=home)
        mbp = Path(home) / "vec.bin"
        mbp.write_bytes(mb)
        folder = env.path.rsplit(":", 1)[0] + ":"        # absolute HFS path ("Volume:...:68kEnvironment:")
        for cmd in (["hmount", str(image), "1"], ["hcopy", "-m", str(mbp), folder], ["humount"]):
            r = subprocess.run(cmd, env=env_vars, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"{' '.join(cmd)}: {r.stderr.strip()}")
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    dirs2, files2 = _parse_catalog_raw(ct)
    new_entry = _find_catalog_file(files2, SIXTYEIGHTK_ENV_PATH.rsplit(":", 1)[0] + ":" + BLUE_BOX_VECTORS_LIB)
    for node_idx in range(len(ct) // 512):
        node = ct[node_idx * 512 : (node_idx + 1) * 512]
        if node[8] != 0xFF:
            continue
        for ri in range(struct.unpack(">H", node[10:12])[0]):
            ro = struct.unpack(">H", node[512 - 2 * (ri + 1) : 512 - 2 * ri])[0]
            klen = node[ro]
            if klen == 0:
                continue
            doff = ro + 1 + klen + ((1 + klen) % 2)
            if node[doff] == 1 and struct.unpack(">I", node[doff + 6 : doff + 10])[0] == folder_id:
                struct.pack_into(">I", ct, node_idx * 512 + doff + 14, folder_md)
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    img[mdb_off + 6 : mdb_off + 10] = ls_mod
    if img[alt_off : alt_off + 2] == b"BD":
        img[alt_off + 6 : alt_off + 10] = ls_mod
    image.write_bytes(bytes(img))
    return {"id": "F-24-R1-68kExceptionVectors-file", "file": new_entry.path, "cnid": new_entry.cnid,
            "data_size": new_entry.d_lg_len, "rsrc_size": new_entry.r_lg_len,
            "pef_sha256": hashlib.sha256(vectors_pef).hexdigest()}


CANONICAL_68K_VECTORS_PEF = REPO_ROOT / "config/pef/canonical/68kExceptionVectors.pef"
CANONICAL_68K_VECTORS_SHA256 = "00148f22632e6f74877f95c8fc66273b73a40f6f6b34b34eb7277663b5d73b4a"   # tracked build input

PROCESS_SERVER_PATH = ":Server Libraries:ProcessServer"
PROCESS_SERVER_SHA256 = "66e3175dbd5dc39aff399430f2b342a79d7dcc80fdaa8fea3ab1c1dd133dcda1"   # D11E4 original


def pef_append_import(pef: bytes, lib_name: str, sym_name: str, sym_class: int = 2) -> tuple[bytes, int, int]:
    """Append-only import of `sym_name` from `lib_name` into a PEF container.

    Adds a new import-library entry (one symbol, index = old symbol count, so existing imported-symbol
    indices and relocations are untouched), grows the data section's zero-filled tail by 4 bytes for a
    new TOC slot, and appends relocations RelocSetPosition(slot) + RelocSmByImport(index) to the data
    section's relocation block so CFM binds the slot to the symbol's transition vector.
    Returns (new_pef, slot_offset_in_data_section, data_section_index). The loader section must be the
    last section, and the data section's relocation block must be the last block.
    """
    nsec = struct.unpack(">H", pef[32:34])[0]
    hdrs = [bytearray(pef[40 + 28 * i : 68 + 28 * i]) for i in range(nsec)]
    li = [i for i, h in enumerate(hdrs) if h[24] == 4][0]
    di = [i for i, h in enumerate(hdrs) if h[24] in (1, 2)][0]
    _, _, total_l, _, packed_l, off_l = struct.unpack(">iIIIII", hdrs[li][:24])
    if off_l + packed_l != len(pef):
        raise ValueError("loader section is not the last section")
    ld = bytes(pef[off_l : off_l + packed_l])
    h = list(struct.unpack(">iIiIiIIIIIIIII", ld[:56]))
    nlibs, nsyms, nrel, rel_off, str_off, hash_off = h[6], h[7], h[8], h[9], h[10], h[11]
    sym_tab = 56 + 24 * nlibs
    rh_tab = sym_tab + 4 * nsyms
    rhs = [list(struct.unpack(">HHII", ld[rh_tab + 12 * k : rh_tab + 12 * k + 12])) for k in range(nrel)]
    blk = [k for k, r in enumerate(rhs) if r[0] == di]
    if not blk:
        raise ValueError("data section has no relocation block")
    k = blk[0]
    blk_end = rel_off + rhs[k][3] + 2 * rhs[k][2]
    if blk_end != str_off:
        raise ValueError("data relocation block is not the last block")
    data_total = struct.unpack(">I", hdrs[di][8:12])[0]
    slot = (data_total + 3) & ~3
    struct.pack_into(">I", hdrs[di], 8, slot + 4)                       # totalSize: one more zero-filled word
    new_strings = ld[str_off:hash_off]
    lib_noff = len(new_strings)
    new_strings += lib_name.encode("mac_roman") + b"\0"
    sym_noff = len(new_strings)
    new_strings += sym_name.encode("mac_roman") + b"\0"
    new_strings += b"\0" * ((-(str_off + 28 + 6 + len(new_strings))) % 4)
    relocs = struct.pack(">HHH", 0xA000 | ((slot >> 16) & 0x3FF), slot & 0xFFFF, 0x6000 | nsyms)
    rhs[k][2] += 3
    out = bytearray()
    h[6], h[7] = nlibs + 1, nsyms + 1
    h[9] = rel_off + 28
    h[10] = str_off + 28 + 6
    h[11] = h[10] + len(new_strings)
    out += struct.pack(">iIiIiIIIIIIIII", *h)
    out += ld[56:sym_tab] + struct.pack(">IIIIIBBH", lib_noff, 0, 0, 1, nsyms, 0, 0, 0)
    out += ld[sym_tab:rh_tab] + struct.pack(">I", (sym_class << 24) | sym_noff)
    out += b"".join(struct.pack(">HHII", *r) for r in rhs)
    out += ld[rel_off:str_off] + relocs + new_strings + ld[hash_off:]
    container = bytearray(pef[:off_l])
    for i, hh in enumerate(hdrs):
        container[40 + 28 * i : 68 + 28 * i] = hh
    struct.pack_into(">III", container, 40 + 28 * li + 8, len(out), len(out), len(out))
    return bytes(container) + bytes(out), slot, di


def _obit_region_code(start: int, toc_disp: int) -> bytes:
    """sendAppDiedMessage code+0x631c..0x6417 (63 instructions), rewritten to add
    AEPutAttributePtr(&event, keyInteractLevelAttr 'inte', typeEnumerated 'enum', &'alwi', 4)
    through a new TOC slot at r2+toc_disp. Status checks after the 'errn'/'psn ' AEPutParamPtr calls are
    dropped for room; every other status is still stored at 0x40(r1) for the unchanged epilogue."""
    end = start + 63 * 4
    l_ret, l_check = start + 0x134, start + 0xFC          # code+0x6450 epilogue, code+0x6418 error path
    create_ae, put_param, send_ev = start + 0x1148, start + 0x1160, start + 0x1178   # glue stubs
    out: list[int] = []
    pc = lambda: start + 4 * len(out)  # noqa: E731
    def bl(t): out.append(0x48000001 | ((t - pc()) & 0x03FFFFFC))
    def bne(t): out.append(0x40820000 | ((t - pc()) & 0xFFFC))
    out += [0x90610040, 0x2C030000]; bne(l_ret)                                    # AECreateDesc status
    out += [0x38A10038, 0x38C0FFFF, 0x39010044, 0x38607674, 0x3C636165, 0x38806974, 0x3C846F62, 0x38E00000]
    bl(create_ae); out += [0x80410014, 0x90610040, 0x2C030000]; bne(l_check)        # AECreateAppleEvent
    out += [0x38610044, 0x38C10070, 0x3880726E, 0x3C846572, 0x38A06E67, 0x3CA56C6F, 0x38E00004]
    bl(put_param); out += [0x80410014]                                              # 'errn' 'long'
    out += [0x38610044, 0x38C10068, 0x38806E20, 0x3C847073, 0x38A06E20, 0x3CA57073, 0x38E00008]
    bl(put_param); out += [0x80410014]                                              # 'psn ' 'psn '
    out += [0x3C00616C, 0x60007769, 0x9001004C]                                     # 'alwi' -> 0x4c(r1)
    out += [0x38610044, 0x38807465, 0x3C84696E, 0x38A0756D, 0x3CA5656E, 0x38C1004C, 0x38E00004]
    out += [0x81820000 | (toc_disp & 0xFFFF), 0x800C0000, 0x90410014, 0x7C0903A6, 0x804C0004, 0x4E800421,
            0x80410014]                                                             # AEPutAttributePtr
    out += [0x90610040, 0x2C030000]; bne(l_check)
    out += [0x38610044, 0x38800000, 0x38C00000, 0x38A01000, 0x38E0003C]
    bl(send_ev); out += [0x80410014, 0x90610040]                                    # AESendEvent
    if len(out) > (end - start) // 4:
        raise AssertionError("obit rewrite does not fit")
    out += [0x60000000] * ((end - start) // 4 - len(out))
    return b"".join(struct.pack(">I", w) for w in out)


def install_obit_interaction(img: bytearray) -> dict:
    """F-24f: make ProcessServer's 'obit' event carry interaction level 'alwi', so the Finder's
    PresentAlert (gated by TAEvent::CanInteractWithUser on keyInteractLevelAttr) shows the native
    "...has unexpectedly quit, because an error of type N occurred" alert. Copland's AESendEventCore
    ignores send-mode interaction bits, so the attribute must be put on the event explicitly."""
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402

    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, PROCESS_SERVER_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    if hashlib.sha256(old).hexdigest() != PROCESS_SERVER_SHA256:
        raise ValueError("ProcessServer is not the known D11E4 original; refusing F-24f")
    new, slot, di = pef_append_import(old, "AppleEventsPreemptive", "AEPutAttributePtr")
    loader = pef_dump.parse_pef(old)
    main_sec, main_off = loader["entry_points"]["main"]
    toc = struct.unpack(">I", pef_dump.section_image(old, main_sec)[main_off + 4 : main_off + 8])[0]
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]            # section 0 containerOffset
    start, before_len = 0x631C, 63 * 4
    new = bytearray(new)
    seg = bytes(new[code_off + start : code_off + start + before_len])
    if seg[:8] != bytes.fromhex("90610040808100402c040000"[:16]):
        raise ValueError("unexpected sendAppDiedMessage bytes")
    new[code_off + start : code_off + start + before_len] = _obit_region_code(start, slot - toc)
    if len(new) > ent.d_py_len:
        raise ValueError(f"ProcessServer grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "F-24f-ProcessServer-obit-interact-alwi", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "toc_slot": f"data+0x{slot:x} (r2{slot - toc:+#x})",
            "sha256": hashlib.sha256(new).hexdigest()}


HILISTS_PATH = ":System Libraries:HIPanelsBundle:HILists"
HILISTS_SHA256 = "7bf3dea33c4c70a191b80b4f20197fee78b7f1b6f4528a2cc141dfbb1bff3e2f"   # D11E4 original
HILISTS_GETRESINFO_CALL = 0xB300     # HashMenuShadow: bl GetResInfo((**menu).menuProc, nil, &type, nil)
HILISTS_GETRESINFO_GLUE = 0xBDC0     # cross-fragment glue for Resources:GetResInfo


def pef_grow_code_section(pef: bytes, extra: bytes) -> tuple[bytes, int]:
    """Append `extra` to the end of the (unpacked, kind 0) code section of a PEF container.

    Every section stored after the code section in the file moves down by len(extra); section contents,
    relocations (section-relative) and exports are unchanged. Returns (new_pef, offset_of_extra_in_code)."""
    if len(extra) % 4:
        raise ValueError("extra code must be a multiple of 4 bytes")
    nsec = struct.unpack(">H", pef[32:34])[0]
    hdrs = [bytearray(pef[40 + 28 * i : 68 + 28 * i]) for i in range(nsec)]
    ci = [i for i, h in enumerate(hdrs) if h[24] == 0][0]
    _, _, total_c, unpacked_c, packed_c, off_c = struct.unpack(">iIIIII", hdrs[ci][:24])
    if not (total_c == unpacked_c == packed_c):
        raise ValueError("code section is not a plain unpacked section")
    end = off_c + packed_c
    for i, h in enumerate(hdrs):
        off = struct.unpack(">I", h[20:24])[0]
        if i != ci and off >= end:
            struct.pack_into(">I", h, 20, off + len(extra))
    struct.pack_into(">III", hdrs[ci], 8, total_c + len(extra), unpacked_c + len(extra), packed_c + len(extra))
    out = bytearray(pef[:end]) + extra + pef[end:]
    for i, h in enumerate(hdrs):
        out[40 + 28 * i : 68 + 28 * i] = h
    return bytes(out), total_c


def _ppc_branch(frm: int, to: int, link: bool) -> int:
    return 0x48000000 | ((to - frm) & 0x03FFFFFC) | (1 if link else 0)


def hilists_menuproc_guard_pef(old: bytes) -> tuple[bytes, int]:
    """The D6 HILists transform on the fragment bytes (see install_hilists_menuproc_guard).
    Returns (new_pef, stub_offset_in_code)."""
    if hashlib.sha256(old).hexdigest() != HILISTS_SHA256:
        raise ValueError("HILists is not the known D11E4 original; refusing the D6 menuProc guard")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    call = code_off + HILISTS_GETRESINFO_CALL
    if old[call - 0x10 : call + 4] != bytes.fromhex("8066000638a10040388000007c86237848000ac1"):
        raise ValueError("unexpected HashMenuShadow bytes at the GetResInfo call")
    grown, stub = pef_grow_code_section(old, b"\0" * 16)
    new = bytearray(grown)
    words = [0x90410014, 0x2C030000, 0x4D820020, _ppc_branch(stub + 12, HILISTS_GETRESINFO_GLUE, False)]
    new[code_off + stub : code_off + stub + 16] = b"".join(struct.pack(">I", w) for w in words)
    struct.pack_into(">I", new, call, _ppc_branch(HILISTS_GETRESINFO_CALL, stub, True))
    return bytes(new), stub


def install_hilists_menuproc_guard(img: bytearray) -> dict:
    """D6 (comparison defect, Lemmings "missing resources"): HILists HashMenuShadow (called from
    HIMenu::InitMenu on every GetMenu) calls GetResInfo((**menu).menuProc, nil, &type, nil) only to learn
    whether menuProc is an 'MDEF' resource, and handles a nil menuProc right after. On Copland menuProc is
    nil (native menu definition), so GetResInfo fails and leaves ResErr = resNotFound (-192) behind the
    application's GetMenu; programs that check ResError after GetMenu (Lemmings) then refuse to run. On
    7.5.5 menuProc is the MDEF 0 resource and ResErr stays noErr.

    Fix: a 16-byte stub appended to the code section (stw r2,0x14(r1); cmpwi r3,0; beqlr; b <GetResInfo
    glue>), and HashMenuShadow's call redirected to it. A nil handle skips GetResInfo (type stays 0, as
    before); any real handle takes the unchanged path."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, HILISTS_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, stub = hilists_menuproc_guard_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"HILists grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D6-HILists-HashMenuShadow-nil-menuProc-guard", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "call": f"code+0x{HILISTS_GETRESINFO_CALL:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


def build_golden_image(
    src: Path,
    dst: Path | None,
    in_place: bool = False,
    expand_mb: int = 256,
    gossamer: bool = False,
    perm_pool_2mb: bool | None = None,
    finder_menu_title: str | None = None,
    blue_box_vectors_pef: Path | None = None,
    classic_compat: bool = False,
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

    vectors_notes: list[dict] = []
    vectors_pef = blue_box_vectors_pef.read_bytes() if blue_box_vectors_pef is not None else None
    if vectors_pef is not None and hashlib.sha256(vectors_pef).hexdigest() != CANONICAL_68K_VECTORS_SHA256:
        print(f"WARNING: {blue_box_vectors_pef} is not the canonical 68kExceptionVectors.pef "
              f"({CANONICAL_68K_VECTORS_SHA256[:16]}...). The image will work but will not match the project's "
              f"fingerprints; use {CANONICAL_68K_VECTORS_PEF.relative_to(REPO_ROOT)}.", file=sys.stderr)
    if vectors_pef is not None:
        vectors_notes.append(install_blue_box_68k_vectors(img, vectors_pef))
        vectors_notes.append(install_obit_interaction(img))

    compat_notes: list[dict] = []
    if classic_compat:
        compat_notes.append(install_hilists_menuproc_guard(img))

    dst_res.parent.mkdir(parents=True, exist_ok=True)
    dst_res.write_bytes(bytes(img))
    if vectors_pef is not None:
        vectors_notes.append(add_blue_box_68k_vectors_file(dst_res, vectors_pef))
        img = bytearray(dst_res.read_bytes())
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
        "blue_box_68k_vectors": vectors_notes,
        "classic_compat": compat_notes,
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
    parser.add_argument(
        "--blue-box-68k-vectors",
        type=Path,
        default=None,
        metavar="PEF",
        help="F-24 R1 + F-24f: install the 68kExceptionVectors library (canonical, tracked: "
        "config/pef/canonical/68kExceptionVectors.pef), make 68kEnvironment import it (weak), and set the "
        "ProcessServer 'obit' interaction level",
    )
    parser.add_argument(
        "--classic-compat",
        action="store_true",
        help="Beta B3 68K/classic compatibility fixes found by the native comparison (plan B3-NATIVE-CMP-01); "
        "currently D6: HILists HashMenuShadow nil-menuProc guard (no stale ResErr after GetMenu)",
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
        blue_box_vectors_pef=args.blue_box_68k_vectors,
        classic_compat=args.classic_compat,
    )
    if args.json_report is not None:
        args.json_report.parent.mkdir(parents=True, exist_ok=True)
        args.json_report.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
