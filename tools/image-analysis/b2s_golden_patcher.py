#!/usr/bin/env python3
"""
b2s_golden_patcher.py — Reproducible Copland D11E4 B2-S (& Gossamer) Golden Image Builder

Builds a patched Copland Beta B2-S ("Outer Banks") disk image non-destructively (Rule 15:
refuses src == dst unless --in-place is explicitly specified) by:
  1. Optional Gossamer F-11..F-22 pre-patches (--gossamer) applied before volume repack.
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
    """Delegate Gossamer F-11..F-22 patching to tools/boot/gossamer_f11_f12_llnub_probe.py.

    F-22 (DBAT3 gGrandCentralBase pin) was verified on the 1gb tester image in B2-S but never carried
    into this builder; without it the Gossamer golden faults at > 128 MB RAM (F-25, 2026-12-06).
    """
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
        patch_f22=True,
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
    68kEnvironment folder (see add_library_file)."""
    note = add_library_file(image, SIXTYEIGHTK_ENV_PATH, BLUE_BOX_VECTORS_LIB, vectors_pef)
    note["id"] = "F-24-R1-68kExceptionVectors-file"
    return note


def _folder_records(ct: bytes | bytearray, folder_id: int) -> list[int]:
    """Catalog byte offsets of the folder record(s) whose dirDirID is `folder_id`."""
    out = []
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
                out.append(node_idx * 512 + doff)
    return out


def _hcopy_macbinary_keep_dates(image: Path, folder: str, folder_id: int, mb: bytes, label: str) -> None:
    """On the written output image (never the source): copy MacBinary `mb` into the HFS folder `folder`
    (absolute path ending in ':') with hfsutils, then restore the timestamps hfsutils sets from the clock
    (MDB drLsMod in the primary and alternate MDB, and the folder's dirMdDat) so builds stay
    bit-reproducible."""
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    ct = read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    recs = _folder_records(ct, folder_id)
    if not recs:
        raise ValueError(f"folder record of {label} not found")
    folder_md = struct.unpack(">I", ct[recs[-1] + 14 : recs[-1] + 18])[0]
    mdb_off = vol.hfs_base + 1024
    alt_off = vol.hfs_base + vol.hfs_part_secs * 512 - 1024
    ls_mod = img[mdb_off + 6 : mdb_off + 10]
    with tempfile.TemporaryDirectory(prefix="bbvec_") as home:
        env_vars = dict(os.environ, HOME=home)
        mbp = Path(home) / "vec.bin"
        mbp.write_bytes(mb)
        # hfsutils compares raw Mac Roman names, so the HFS path goes in as Mac Roman bytes
        for cmd in (["hmount", str(image), "1"], ["hcopy", "-m", str(mbp), folder.encode("mac_roman")],
                    ["humount"]):
            r = subprocess.run(cmd, env=env_vars, capture_output=True)
            if r.returncode != 0:
                raise RuntimeError(f"{cmd!r}: {r.stderr.decode('mac_roman', 'replace').strip()}")
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    for off in _folder_records(ct, folder_id):
        struct.pack_into(">I", ct, off + 14, folder_md)
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    img[mdb_off + 6 : mdb_off + 10] = ls_mod
    if img[alt_off : alt_off + 2] == b"BD":
        img[alt_off + 6 : alt_off + 10] = ls_mod
    image.write_bytes(bytes(img))


def add_library_file(image: Path, sibling_path: str, lib_name: str, lib_pef: bytes,
                     file_type: bytes = b"shlb") -> dict:
    """On the written output image (never the source): add a project-built shared library `lib_name`
    (type `file_type`, default 'shlb'; 'ndrv' for a Hardware Support plug-in such as the Block Storage
    plug-ins; creator 'maxx', a cfrg derived from the sibling's) to the folder of the existing file
    `sibling_path`, with hfsutils; then restore the timestamps hfsutils sets from the clock (MDB drLsMod
    in the primary and alternate MDB, and the folder's dirMdDat) so builds stay bit-reproducible."""
    vectors_pef = lib_pef
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    ct = read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    dirs, files = _parse_catalog_raw(ct)
    env = _find_catalog_file(files, sibling_path)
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
        raise ValueError(f"{sibling_path} has no cfrg resource")
    rec = env.leaf_node * 512 + env.data_off
    cr_dat, md_dat = struct.unpack(">II", ct[rec + 44 : rec + 52])   # filCrDat / filMdDat
    folder_id = env.par_id
    mb = _macbinary(lib_name, file_type, b"maxx", vectors_pef,
                    _resource_fork_single(b"cfrg", 0, library_cfrg(cfrg_tmpl, lib_name)), cr_dat, md_dat)
    folder = env.path.rsplit(":", 1)[0] + ":"        # absolute HFS path ("Volume:...:68kEnvironment:")
    _hcopy_macbinary_keep_dates(image, folder, folder_id, mb, sibling_path)
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    _, files2 = _parse_catalog_raw(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    new_entry = _find_catalog_file(files2, sibling_path.rsplit(":", 1)[0] + ":" + lib_name)
    return {"id": f"{lib_name}-file", "file": new_entry.path, "cnid": new_entry.cnid,
            "data_size": new_entry.d_lg_len, "rsrc_size": new_entry.r_lg_len,
            "pef_sha256": hashlib.sha256(vectors_pef).hexdigest()}


# Owner request 2026-12-07; intentionally undocumented.
KEEPSAKE_PICT = REPO_ROOT / "config/pict/keepsake.pict"
KEEPSAKE_SHA256 = "5f4038661b9dd1746c5a169624eb43070511cbe078a01df0fc999fafa3036b2b"   # tracked build input
KEEPSAKE_NAME = "Bikes In Beaufort"
KEEPSAKE_SIBLING = ":Mac OS Folder:Preferences:ColorSync™ Profiles:Default System Profile"


def _ensure_keepsake_folder(image: Path) -> tuple[str, int, int, int]:
    """End-user builds from the .sit only (a fresh, never-booted volume has no Preferences folder yet; the
    golden path never comes here): create the folders of KEEPSAKE_SIBLING that are missing with hfsutils
    hmkdir, date each new folder like 'Mac OS Folder', and restore every timestamp hfsutils takes from the
    clock (the parents' dirMdDat and the MDB drLsMod), so builds stay bit-reproducible.
    Returns (absolute folder path ending in ':', folder CNID, crDat, mdDat) for the new file."""
    def catalog() -> tuple[bytearray, object, bytearray, dict]:
        img = bytearray(image.read_bytes())
        vol = parse_hfs_volume(img)
        ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
        dirs, _ = _parse_catalog_raw(ct)
        return img, vol, ct, dirs

    def child(dirs: dict, parent: int, name: str) -> int | None:
        hits = [cnid for cnid, (par, nm) in dirs.items() if par == parent and nm == name]
        return hits[0] if len(hits) == 1 else None

    img, vol, ct, dirs = catalog()
    volume = dirs[2][1]
    names = KEEPSAKE_SIBLING.strip(":").split(":")[:-1]     # Mac OS Folder, Preferences, ColorSync™ Profiles
    base = child(dirs, 2, names[0])
    if base is None:
        raise ValueError(f"folder {names[0]!r} not found at the volume root")
    base_rec = _folder_records(ct, base)[-1]
    cr_dat, md_dat = struct.unpack(">II", ct[base_rec + 10 : base_rec + 18])   # dirCrDat / dirMdDat
    mdb_off = vol.hfs_base + 1024
    alt_off = vol.hfs_base + vol.hfs_part_secs * 512 - 1024
    ls_mod = bytes(img[mdb_off + 6 : mdb_off + 10])
    parent, path, created, parent_md = base, volume + ":" + names[0], [], {}
    for name in names[1:]:
        path += ":" + name
        cnid = child(dirs, parent, name)
        if cnid is None:
            parent_md[parent] = struct.unpack(">I", ct[_folder_records(ct, parent)[-1] + 14 :][:4])[0]
            with tempfile.TemporaryDirectory(prefix="keepdir_") as home:
                env_vars = dict(os.environ, HOME=home)
                for cmd in (["hmount", str(image), "1"], ["hmkdir", path.encode("mac_roman")], ["humount"]):
                    r = subprocess.run(cmd, env=env_vars, capture_output=True)
                    if r.returncode != 0:
                        raise RuntimeError(f"{cmd!r}: {r.stderr.decode('mac_roman', 'replace').strip()}")
            img, vol, ct, dirs = catalog()
            cnid = child(dirs, parent, name)
            if cnid is None:
                raise ValueError(f"hmkdir did not create {path!r}")
            created.append(cnid)
        parent = cnid
    if created:
        for cnid in created:
            for off in _folder_records(ct, cnid):
                struct.pack_into(">II", ct, off + 10, cr_dat, md_dat)
        for cnid, old_md in parent_md.items():
            if cnid not in created:
                for off in _folder_records(ct, cnid):
                    struct.pack_into(">I", ct, off + 14, old_md)
        write_fork(img, vol, vol.ct_exts, bytes(ct))
        img[mdb_off + 6 : mdb_off + 10] = ls_mod
        if img[alt_off : alt_off + 2] == b"BD":
            img[alt_off + 6 : alt_off + 10] = ls_mod
        image.write_bytes(bytes(img))
    return path + ":", parent, cr_dat, md_dat


def add_keepsake_file(image: Path, pict: bytes) -> dict:
    """On the written output image (never the source): add a PICT document (type 'PICT', creator
    'ttxt') beside KEEPSAKE_SIBLING, dated like it so builds stay bit-reproducible. On a fresh volume
    without that sibling (end-user builds from the .sit), the folders are created first and the file
    is dated like 'Mac OS Folder' (_ensure_keepsake_folder)."""
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    ct = read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    _, files = _parse_catalog_raw(ct)
    if any(f.path.endswith(KEEPSAKE_SIBLING) for f in files):
        sib = _find_catalog_file(files, KEEPSAKE_SIBLING)
        rec = sib.leaf_node * 512 + sib.data_off
        cr_dat, md_dat = struct.unpack(">II", ct[rec + 44 : rec + 52])   # filCrDat / filMdDat
        folder, folder_id = sib.path.rsplit(":", 1)[0] + ":", sib.par_id
    else:
        folder, folder_id, cr_dat, md_dat = _ensure_keepsake_folder(image)
    mb = _macbinary(KEEPSAKE_NAME, b"PICT", b"ttxt", pict, b"", cr_dat, md_dat)
    _hcopy_macbinary_keep_dates(image, folder, folder_id, mb, KEEPSAKE_SIBLING)
    img = bytearray(image.read_bytes())
    vol = parse_hfs_volume(img)
    _, files2 = _parse_catalog_raw(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    new_entry = _find_catalog_file(files2, KEEPSAKE_SIBLING.rsplit(":", 1)[0] + ":" + KEEPSAKE_NAME)
    return {"id": "keepsake-file", "file": new_entry.path, "cnid": new_entry.cnid,
            "data_size": new_entry.d_lg_len, "pict_sha256": hashlib.sha256(pict).hexdigest()}


CANONICAL_68K_VECTORS_PEF = REPO_ROOT / "config/pef/canonical/68kExceptionVectors.pef"
CANONICAL_68K_VECTORS_SHA256 = "d3e98577f6a6e7d6cf55949e7bd7ef8017dead5b5dfe871de810819b436a6337"   # tracked build input
CANONICAL_GESTALT_HW_PEF = REPO_ROOT / "config/pef/canonical/GestaltHardware.pef"
CANONICAL_GESTALT_HW_SHA256 = "5fa7367745283bb68dfce6b5fab5eb45c2fe91e71440d3ad643a807ff6127198"   # tracked build input

PROCESS_SERVER_PATH = ":Server Libraries:ProcessServer"
PROCESS_SERVER_SHA256 = "66e3175dbd5dc39aff399430f2b342a79d7dcc80fdaa8fea3ab1c1dd133dcda1"   # D11E4 original


def pef_loader_last(pef: bytes) -> bytes:
    """Re-lay a PEF container so its loader section is stored last (some D11E4 fragments store it first).
    Section headers keep their order; each section's bytes move unchanged to a 16-byte-aligned offset, in
    the order: every non-loader section by its old file offset, then the loader. Loader-internal offsets
    and relocations are section-relative, so nothing else changes."""
    nsec = struct.unpack(">H", pef[32:34])[0]
    hdrs = [bytearray(pef[40 + 28 * i : 68 + 28 * i]) for i in range(nsec)]
    li = [i for i, h in enumerate(hdrs) if h[24] == 4][0]
    def span(i: int) -> tuple[int, int]:
        packed, off = struct.unpack(">II", hdrs[i][16:24])
        return off, packed
    if span(li)[0] == max(span(i)[0] for i in range(nsec) if span(i)[1]):
        return pef
    order = sorted((i for i in range(nsec) if i != li and span(i)[1]), key=lambda i: span(i)[0]) + [li]
    out = bytearray(pef[: 40 + 28 * nsec])
    for i in order:
        out += b"\0" * (-len(out) % 16)
        off, packed = span(i)
        struct.pack_into(">I", hdrs[i], 20, len(out))
        out += pef[off : off + packed]
    for i, h in enumerate(hdrs):
        out[40 + 28 * i : 68 + 28 * i] = h
    return bytes(out)


def pef_append_import(pef: bytes, lib_name: str, sym_name: str, sym_class: int = 2,
                      weak: bool = False) -> tuple[bytes, int, int]:
    """Append-only import of `sym_name` from `lib_name` into a PEF container.

    Adds a new import-library entry (one symbol, index = old symbol count, so existing imported-symbol
    indices and relocations are untouched), grows the data section's zero-filled tail by 4 bytes for a
    new TOC slot, and appends relocations RelocSetPosition(slot) + RelocSmByImport(index) to the data
    section's relocation block so CFM binds the slot to the symbol's transition vector. With `weak`, the
    library and the symbol are weak imports (the slot stays nil if the library or symbol is absent).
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
    lib_options = PEF_WEAK_IMPORT_LIB if weak else 0
    sym_flags = PEF_WEAK_IMPORT_SYM if weak else 0
    out += ld[56:sym_tab] + struct.pack(">IIIIIBBH", lib_noff, 0, 0, 1, nsyms, lib_options, 0, 0)
    out += ld[sym_tab:rh_tab] + struct.pack(">I", ((sym_class | sym_flags) << 24) | sym_noff)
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


FILES_PATH = ":System Libraries:Files"
FILES_SHA256 = "bc05eb4bb854863126a89fc151dc1541f664d9af8cbfd17a2bb0b874c9b099b6"   # D11E4 original
FILES_STREAMWRITE_CALL = 0x13420     # WriteComn: bl FSStreamWrite(stream, &pos, mode, &io, &actual, &newPos)
FILES_STREAMWRITE_GLUE = 0x260F0     # cross-fragment glue for FileManager:FSStreamWrite


def _ppc(op: str, *a: int) -> int:
    """The few PowerPC instructions the compatibility stubs need (D-form / X-form / branches)."""
    if op == "lwz":   d, disp, ra = a; return 0x80000000 | d << 21 | ra << 16 | (disp & 0xFFFF)
    if op == "stw":   s, disp, ra = a; return 0x90000000 | s << 21 | ra << 16 | (disp & 0xFFFF)
    if op == "li":    d, imm = a;      return 0x38000000 | d << 21 | (imm & 0xFFFF)
    if op == "addi":  d, ra, imm = a;  return 0x38000000 | d << 21 | ra << 16 | (imm & 0xFFFF)
    if op == "cmpwi": ra, imm = a;     return 0x2C000000 | ra << 16 | (imm & 0xFFFF)
    if op == "add":   d, ra, rb = a;   return 0x7C000214 | d << 21 | ra << 16 | rb << 11
    if op == "mr":    d, s = a;        return 0x7C000378 | s << 21 | d << 16 | s << 11
    if op == "blr":   return 0x4E800020
    raise ValueError(op)


def _files_zero_write_stub(stub: int) -> bytes:
    """Stub for the WriteComn -> FSStreamWrite call (r3 stream, r4 &{pos64, mode}, r5 flags, r6 &{buf, count, 1},
    r7 &actual (already 0), r8 &newPos64; caller frame: FCB pointer at 0x40(r1), FCB mark +0x10, EOF +0x8).
    A 0-byte write returns noErr with the position System 7.5.5 leaves (fsAtMark: mark; fsFromStart: offset;
    fsFromLEOF: EOF + offset; fsFromMark: mark + offset); any other write goes to FSStreamWrite unchanged."""
    w: list[int] = []
    pc = lambda: stub + 4 * len(w)  # noqa: E731
    w += [_ppc("stw", 2, 0x14, 1), _ppc("lwz", 0, 4, 6), _ppc("cmpwi", 0, 0)]
    bne_glue = len(w); w.append(0)                                     # bne -> glue (patched below)
    w += [_ppc("lwz", 9, 0x40, 1), _ppc("lwz", 10, 0x10, 9),            # FCB, mark
          _ppc("lwz", 11, 8, 4), _ppc("lwz", 12, 4, 4)]                  # mode, offset (low word)
    w.append(_ppc("cmpwi", 11, 1)); beq1 = len(w); w.append(0)
    w.append(_ppc("cmpwi", 11, 2)); beq2 = len(w); w.append(0)
    w.append(_ppc("cmpwi", 11, 3)); bne_st = len(w); w.append(0)
    w.append(_ppc("add", 10, 10, 12)); b_st1 = len(w); w.append(0)     # fsFromMark: mark + offset
    l1 = pc(); w.append(_ppc("mr", 10, 12)); b_st2 = len(w); w.append(0)  # fsFromStart: offset
    l2 = pc(); w += [_ppc("lwz", 10, 8, 9), _ppc("add", 10, 10, 12)]      # fsFromLEOF: EOF + offset
    lst = pc()
    w += [_ppc("li", 0, 0), _ppc("stw", 0, 0, 8), _ppc("stw", 10, 4, 8), _ppc("li", 3, 0), _ppc("blr")]
    lglue = pc(); w.append(_ppc_branch(lglue, FILES_STREAMWRITE_GLUE, False))
    def bc(idx: int, cond: int, target: int) -> None:                   # cond: 0x4082 bne, 0x4182 beq
        w[idx] = (cond << 16) | ((target - (stub + 4 * idx)) & 0xFFFC)
    bc(bne_glue, 0x4082, lglue)
    bc(beq1, 0x4182, l1)
    bc(beq2, 0x4182, l2)
    bc(bne_st, 0x4082, lst)                                            # fsAtMark (0): r10 = mark
    w[b_st1] = _ppc_branch(stub + 4 * b_st1, lst, False)
    w[b_st2] = _ppc_branch(stub + 4 * b_st2, lst, False)
    return b"".join(struct.pack(">I", x) for x in w)


def files_zero_write_pef(old: bytes) -> tuple[bytes, int]:
    """D3 transform on the Files fragment bytes. Returns (new_pef, stub_offset_in_code)."""
    if hashlib.sha256(old).hexdigest() != FILES_SHA256:
        raise ValueError("Files is not the known D11E4 original; refusing the D3 zero-length write fix")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    call = code_off + FILES_STREAMWRITE_CALL
    if old[call - 8 : call + 4] != bytes.fromhex("38e100803901008448012cd1"):
        raise ValueError("unexpected WriteComn bytes at the FSStreamWrite call")
    probe = _files_zero_write_stub(0)
    grown, stub = pef_grow_code_section(old, b"\0" * len(probe))
    new = bytearray(grown)
    new[code_off + stub : code_off + stub + len(probe)] = _files_zero_write_stub(stub)
    struct.pack_into(">I", new, call, _ppc_branch(FILES_STREAMWRITE_CALL, stub, True))
    return bytes(new), stub


def install_files_zero_write(img: bytearray) -> dict:
    """D3 (HyperCard): Copland's file cache rejects a 0-byte write with paramErr (FSCommon:CacheWriteRange gets
    no buffer), so Clipboard:UnloadScrap's FSWrite of an empty scrap fails and HyperCard crashes on the error
    path. System 7.5.5 returns noErr for a 0-byte write. The stub answers 0-byte writes in Files:WriteComn
    before they reach the file system server."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, FILES_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, stub = files_zero_write_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Files grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D3-Files-WriteComn-zero-length-write", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "call": f"code+0x{FILES_STREAMWRITE_CALL:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


HFSFS_PATH = ":System Libraries:HFSFileSystem"
HFSFS_SHA256 = "dae63d58c1e0ad8e8ca7031cd9e0adc68309df30d8f1530026a51bbd54616a07"   # D11E4 original
# Patch sites (code offsets) and the instruction each one replaces.
HFSFS_SITES = {
    "P1_MappedFileOpen_setflag": (0x0E10, 0x90C5002C),   # stw r6,0x2c(r5): path flags |= mapped (0x20000000)
    "P2_CheckPrivileges_loop":   (0xB2D4, 0x81010054),   # lwz r8,0x54(r1): next path to compare
    "P3_StreamWrite_position":   (0x91D4, 0x48014D1D),   # bl ConvertToAbsolute -> absolute start at 0x58(r1)
    "P4_SetEOF_truncate_check":  (0xC0E4, 0x28850000),   # cmplwi cr1,r5,0 (path has truncate access?)
}
HFSFS_CONVERT_TO_ABSOLUTE = 0x1DEF0
HFSFS_CHECKPRIV_CONTINUE = 0xB2D8
HFSFS_CHECKPRIV_NEXT = 0xB3CC


class _Asm:
    """Tiny PowerPC assembler with labels, for the HFSFileSystem stubs (32-bit, big-endian)."""

    def __init__(self, base: int) -> None:
        self.base, self.w, self.fix, self.lab = base, [], [], {}

    def pc(self) -> int:
        return self.base + 4 * len(self.w)

    def label(self, name: str) -> None:
        self.lab[name] = self.pc()

    def i(self, word: int) -> None:
        self.w.append(word & 0xFFFFFFFF)

    def lwz(self, d, disp, a): self.i(0x80000000 | d << 21 | a << 16 | (disp & 0xFFFF))
    def stw(self, s, disp, a): self.i(0x90000000 | s << 21 | a << 16 | (disp & 0xFFFF))
    def addi(self, d, a, imm): self.i(0x38000000 | d << 21 | a << 16 | (imm & 0xFFFF))
    def addis(self, d, a, imm): self.i(0x3C000000 | d << 21 | a << 16 | (imm & 0xFFFF))
    def andis_(self, a, s, imm): self.i(0x74000000 | s << 21 | a << 16 | (imm & 0xFFFF))
    def cmpwi(self, a, imm): self.i(0x2C000000 | a << 16 | (imm & 0xFFFF))
    def cmplwi(self, cr, a, imm): self.i(0x28000000 | cr << 23 | a << 16 | (imm & 0xFFFF))
    def cmplw(self, cr, a, b): self.i(0x7C000040 | cr << 23 | a << 16 | b << 11)

    def bc(self, bo: int, bi: int, target: str) -> None:
        self.fix.append((len(self.w), "bc", target)); self.i(0x40000000 | bo << 21 | bi << 16)

    def b(self, target, link: bool = False) -> None:
        self.fix.append((len(self.w), "b", target)); self.i(0x48000000 | (1 if link else 0))

    def beq(self, t, cr=0): self.bc(12, 4 * cr + 2, t)
    def bne(self, t, cr=0): self.bc(4, 4 * cr + 2, t)
    def bge(self, t, cr=0): self.bc(4, 4 * cr + 0, t)
    def beqlr(self, cr=0): self.i(0x4C000020 | 12 << 21 | (4 * cr + 2) << 16)

    def bytes(self) -> bytes:
        for idx, kind, target in self.fix:
            dest = self.lab[target] if isinstance(target, str) else target
            disp = dest - (self.base + 4 * idx)
            if kind == "bc":
                if not -0x8000 <= disp < 0x8000:
                    raise ValueError("conditional branch out of range")
                self.w[idx] |= disp & 0xFFFC
            else:
                self.w[idx] |= disp & 0x03FFFFFC
        return b"".join(struct.pack(">I", x) for x in self.w)


def _hfsfs_mapped_append_stubs(base: int) -> tuple[bytes, dict[str, int]]:
    """D2 option A stubs for HFSFileSystem (layout: path+0x2c flags, bit 0x20000000 = mapped-file path;
    path+0x38 fork CB; path+0x64/0x68 mark (unused by mapped paths); fork+0x34 path list head;
    fork+0x4c/0x50 logical EOF). Returns (code, entry offsets)."""
    a = _Asm(base)
    entry: dict[str, int] = {}
    # P1 (bl): keep the flag store, then remember the fork's logical EOF in the mapped path's mark slot.
    entry["P1"] = a.pc()
    a.stw(6, 0x2C, 5); a.lwz(7, 0x38, 5); a.lwz(0, 0x4C, 7); a.stw(0, 0x64, 5); a.lwz(0, 0x50, 7)
    a.stw(0, 0x68, 5); a.i(0x4E800020)
    # P2 (b): an existing mapped path does not conflict with a new non-mapped path; everything else as before.
    entry["P2"] = a.pc()
    a.lwz(8, 0x54, 1); a.lwz(0, 0x2C, 8); a.andis_(0, 0, 0x2000); a.beq("p2_back")
    a.lwz(11, 0x88, 1); a.lwz(11, 0x2C, 11); a.andis_(11, 11, 0x2000); a.bne("p2_back")
    a.b(HFSFS_CHECKPRIV_NEXT)
    a.label("p2_back"); a.b(HFSFS_CHECKPRIV_CONTINUE)
    # P3 (bl, own frame): ConvertToAbsolute, then refuse a write that starts inside a mapped range.
    entry["P3"] = a.pc()
    a.i(0x7C0802A6); a.stw(0, 8, 1); a.i(0x9421FFC0)                       # mflr r0; stw r0,8(r1); stwu -0x40
    a.b(HFSFS_CONVERT_TO_ABSOLUTE, link=True)
    a.cmpwi(3, 0); a.bne("p3_out")
    # StreamWrite frame: 0x44(r1) = path, 0x48(r1) = fork CB, 0x58(r1) = absolute start (our frame: +0x40)
    a.lwz(11, 0x88, 1); a.lwz(10, 0x98, 1); a.addi(12, 11, 0x34); a.lwz(9, 0, 12)
    a.lwz(8, 0x84, 1)                                                     # writing path (0x44 in StreamWrite)
    a.label("p3_loop"); a.cmplw(0, 9, 12); a.beq("p3_out")
    a.cmplw(0, 9, 8); a.beq("p3_next")                                      # a mapping never restricts its owner
    a.lwz(0, 0x2C, 9); a.andis_(0, 0, 0x2000); a.beq("p3_next")
    a.lwz(0, 0x68, 9); a.cmplw(0, 10, 0); a.bge("p3_next")
    a.addi(3, 0, -0x36); a.addis(3, 3, 0xF501); a.b("p3_out")                # 0xF500FFCA: no write access
    a.label("p3_next"); a.lwz(9, 0, 9); a.b("p3_loop")
    a.label("p3_out"); a.addi(1, 1, 0x40); a.lwz(0, 8, 1); a.i(0x7C0803A6); a.i(0x4E800020)
    # P4 (bl): keep the truncate-access compare; if allowed, refuse an EOF below a mapped range (cr1 = eq).
    entry["P4"] = a.pc()
    a.cmplwi(1, 5, 0); a.beqlr(1)
    a.lwz(6, 0x70, 1); a.lwz(7, 0x3C, 1); a.lwz(8, 0x38, 7); a.addi(9, 8, 0x34); a.lwz(10, 0, 9)
    a.label("p4_loop"); a.cmplw(0, 10, 9); a.beqlr(0)
    a.cmplw(0, 10, 7); a.beq("p4_next")                                     # own path (e.g. a Resource Manager
    a.lwz(0, 0x2C, 10); a.andis_(0, 0, 0x2000); a.beq("p4_next")            # container compacting its own file)
    a.lwz(0, 0x68, 10); a.cmplw(0, 6, 0); a.bge("p4_next")
    a.cmplw(1, 0, 0); a.i(0x4E800020)
    a.label("p4_next"); a.lwz(10, 0, 10); a.b("p4_loop")
    return a.bytes(), entry


def hfsfs_mapped_append_pef(old: bytes) -> tuple[bytes, dict[str, int]]:
    """D2 transform on the HFSFileSystem fragment bytes. Returns (new_pef, stub entry offsets)."""
    if hashlib.sha256(old).hexdigest() != HFSFS_SHA256:
        raise ValueError("HFSFileSystem is not the known D11E4 original; refusing the D2 mapped-append fix")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    for name, (off, word) in HFSFS_SITES.items():
        if struct.unpack(">I", old[code_off + off : code_off + off + 4])[0] != word:
            raise ValueError(f"unexpected HFSFileSystem bytes at {name}")
    size = len(_hfsfs_mapped_append_stubs(0)[0])
    grown, base = pef_grow_code_section(old, b"\0" * size)
    code, entry = _hfsfs_mapped_append_stubs(base)
    new = bytearray(grown)
    new[code_off + base : code_off + base + len(code)] = code
    put = lambda off, w: struct.pack_into(">I", new, code_off + off, w)  # noqa: E731
    put(0x0E10, _ppc_branch(0x0E10, entry["P1"], True))
    put(0xB2D4, _ppc_branch(0xB2D4, entry["P2"], False))
    put(0x91D4, _ppc_branch(0x91D4, entry["P3"], True))
    put(0xC0E4, _ppc_branch(0xC0E4, entry["P4"], True))
    return bytes(new), entry


def install_hfsfs_mapped_append(img: bytearray) -> dict:
    """D2 (ClarisWorks), owner option A: CFM maps a running application's data fork with read access and
    deny-write (CodeFragmentServer:CFMMapFork), so a classic program cannot write to its own file
    (ClarisWorks appends its personalization). With this patch a non-mapped open may coexist with a
    mapped-file path, while every write and EOF change that would touch the mapped range [0, EOF at
    mapping) by any other path is refused (a mapping never restricts its own path, e.g. a Resource Manager
    container that compacts its file); data past it (appends) can be written, as on System 7.5.5."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, HFSFS_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, entry = hfsfs_mapped_append_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"HFSFileSystem grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D2-HFSFileSystem-mapped-fork-append", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stubs": {k: f"code+0x{v:x}" for k, v in entry.items()},
            "sha256": hashlib.sha256(new).hexdigest()}


PROCESSES_PATH = ":System Libraries:Processes"
PROCESSES_SHA256 = "30f464ce77c5592392794009a03c62797cdc77bf2fd7d330b45333e6ef5cdf07"   # D11E4 original
PROCESSES_EXIT_TO_SHELL = 0x12A4     # _eExitToShell: mflr r0; stw r0,8(r1); stwu r1,-80(r1)
PROCESSES_TOC = 0x168                # data-section offset of the TOC (ExitToShell transition vector word 1)
PROCESSES_EXIT_HOOK_DISP = 0x24C4    # must equal kExitHookTocDisp in blue_box_68k_exception_vectors.c


def pef_grow_data_zero_fill(pef: bytes, extra: int) -> tuple[bytes, int]:
    """Add `extra` zero-filled bytes (a multiple of 4) to the end of the data section by raising its
    totalSize; nothing moves. Returns (new_pef, offset_of_new_bytes_in_data)."""
    if extra % 4:
        raise ValueError("extra must be a multiple of 4")
    out = bytearray(pef)
    nsec = struct.unpack(">H", pef[32:34])[0]
    di = [i for i in range(nsec) if pef[40 + 28 * i + 24] in (1, 2)][0]
    total = struct.unpack(">I", pef[40 + 28 * di + 8 : 40 + 28 * di + 12])[0]
    slot = (total + 3) & ~3
    struct.pack_into(">I", out, 40 + 28 * di + 8, slot + extra)
    return bytes(out), slot


def _processes_exit_hook_stub(stub: int) -> bytes:
    """Prologue for _eExitToShell: call the hook word at r2+disp if non-zero, then continue at the
    original entry. The library checks word 3 before it stores the hook."""
    words = [0x7C0802A6, 0x90010008, 0x9421FFC0,              # mflr r0; stw r0,8(r1); stwu r1,-64(r1)
             0x81820000 | PROCESSES_EXIT_HOOK_DISP,           # lwz r12,disp(r2)        (hook: TVector or 0)
             0x2C0C0000, 0x4182001C,                          # cmpwi r12,0; beq skip
             0x90410014, 0x800C0000, 0x804C0004, 0x7C0903A6,  # stw r2,20(r1); lwz r0,0(r12); lwz r2,4(r12); mtctr r0
             0x4E800421, 0x80410014,                          # bctrl; lwz r2,20(r1)
             0x38210040, 0x80010008, 0x7C0803A6,              # skip: addi r1,r1,64; lwz r0,8(r1); mtlr r0
             0x7C0802A6]                                      # mflr r0                 (the replaced instruction)
    words.append(_ppc_branch(stub + 4 * len(words), PROCESSES_EXIT_TO_SHELL + 4, False))
    return b"".join(struct.pack(">I", w) for w in words)


def processes_exit_hook_pef(old: bytes) -> tuple[bytes, int, int]:
    """D13 transform on the Processes fragment: one zero-filled hook word in the data section and an
    _eExitToShell entry that calls through it. Returns (new_pef, stub_code_offset, hook_data_offset)."""
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[PROCESSES_EXIT_TO_SHELL : PROCESSES_EXIT_TO_SHELL + 12] != bytes.fromhex("7c0802a6900100089421ffb0"):
        raise ValueError("unexpected _eExitToShell prologue")
    new, slot = pef_grow_data_zero_fill(old, 4)
    if slot - PROCESSES_TOC != PROCESSES_EXIT_HOOK_DISP:
        raise ValueError(f"hook slot data+0x{slot:x} is not TOC+0x{PROCESSES_EXIT_HOOK_DISP:x}")
    stub = len(code)
    new, at = pef_grow_code_section(new, _processes_exit_hook_stub(stub))
    if at != stub:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + PROCESSES_EXIT_TO_SHELL, _ppc_branch(PROCESSES_EXIT_TO_SHELL, stub, False))
    return bytes(out), stub, slot


def install_processes_exit_hook(img: bytearray) -> dict:
    """D13 (ClarisWorks second launch): D11E4 never disposes a quitting classic application's QuickDraw GX
    graphics clients. All classic applications share the Blue Box process's GX instance, so the client and
    its heap stay on GX's global lists after the application's memory is released, and the next
    GXMemory:NewHeap walks into them. _eExitToShell runs in the quitting application's context; the hook
    lets 68kExceptionVectors (Blue Box only) dispose that application's clients there."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, PROCESSES_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    if hashlib.sha256(old).hexdigest() != PROCESSES_SHA256:
        raise ValueError("Processes is not the known D11E4 original; refusing D13")
    new, stub, slot = processes_exit_hook_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Processes grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D13-Processes-ExitToShell-cleanup-hook", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "hook": f"data+0x{slot:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


RESOURCES_PATH = ":System Libraries:Resources"
RESOURCES_SHA256 = "de4ebde40db00fe3c8516a20fd74a01e6e8b6ac1fbce49dc7676d018f9c842a3"   # D11E4 original
RESOURCES_TERM_DISPOSE_CALL = 0x9B5C   # RsrcFile_TermAdnormal loop: bl DisposeFile(file); next already saved
RESOURCES_DISPOSE_FILE = 0xAE0C        # DisposeFile: frees the record only (map handle, directory, record)
RESOURCES_RSRCFILE_CLOSE = 0xA470      # RsrcFile_Close: unlink from search chain, close fork, RemoveFile


def resources_term_close_pef(old: bytes) -> bytes:
    """D5 transform on the Resources fragment bytes: one branch, no growth."""
    if hashlib.sha256(old).hexdigest() != RESOURCES_SHA256:
        raise ValueError("Resources is not the known D11E4 original; refusing the D5 close-at-termination fix")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    call = code_off + RESOURCES_TERM_DISPOSE_CALL
    if old[call - 4 : call + 8] != bytes.fromhex("8061003c480012b160000000"):
        raise ValueError("unexpected RsrcFile_TermAdnormal bytes at the DisposeFile call")
    new = bytearray(old)
    struct.pack_into(">I", new, call, _ppc_branch(RESOURCES_TERM_DISPOSE_CALL, RESOURCES_RSRCFILE_CLOSE, True))
    return bytes(new)


def install_resources_term_close(img: bytearray) -> dict:
    """D5 (ResEdit/Lemmings second launch, SysError 15): Resources' CFM termination routine (TERM_Resources ->
    RsrcFile_TermAdnormal) frees each of the process's file records with DisposeFile but never closes their
    forks, leaving that to process teardown. A classic application's forks belong to the long-lived Blue Box
    process, so its application file stays open read/write after it quits; the next launch's
    OpenApplicationResourceFork gets opWrErr (-49), no application file is set, and _LoadSeg's
    GetResource('CODE') fails (SysError 15). The fix closes each still-open fork
    before the record is freed: the loop's bl DisposeFile becomes bl RsrcFile_Close, which is what the
    application closing each file itself would run (RsrcFile_Close ends in RemoveFile -> DisposeFile; the
    loop has already saved the next pointer). It covers every process end, crashes included."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, RESOURCES_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = resources_term_close_pef(old)
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    return {"id": "D5-Resources-TERM-close-open-forks", "file": ent.path, "size": len(new),
            "call": f"code+0x{RESOURCES_TERM_DISPOSE_CALL:x} -> RsrcFile_Close code+0x{RESOURCES_RSRCFILE_CLOSE:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


RESOURCES_D5_SHA256 = "565643b3192e430a1634bf917fe63f4aa9e512f3e6ddd3f0d260da5c975c76eb"   # after the D5 fix
RESOURCES_SHADOW_STORES = 0xA9C0      # NewFile: the shadow map's attribute/offset/type-count stores (14 words)
RESOURCES_SHADOW_OLD = bytes.fromhex(
    "81010038" "81280010" "81490000" "b16a0018"     # lwz r8..r10 (map); sth r11(=0),0x18(r10)  typeListOffset
    "81810038" "806c0010" "80a30000" "b165001a"     # lwz r12..r5 (map); sth r11(=0),0x1A(r5)   nameListOffset
    "80c10038" "80860010" "80e40000"                # lwz r6..r7 (map)
    "3900ffff" "3d080001" "b107001c")               # r8 = 0x0000FFFF; sth r8,0x1C(r7)          type count - 1
RESOURCES_SHADOW_NEW = b"".join(struct.pack(">I", w) for w in (
    0x81010038, 0x81280010, 0x81490000,              # lwz r8,0x38(r1); lwz r9,0x10(r8); lwz r10,0(r9): map
    0x3980001C, 0xB18A0018,                          # li r12,28; sth r12,0x18(r10)   typeListOffset = 28
    0x3980001E, 0xB18A001A,                          # li r12,30; sth r12,0x1A(r10)   nameListOffset = 30
    0x3980FFFF, 0xB18A001C,                          # li r12,-1; sth r12,0x1C(r10)   type count - 1 = -1
    0x916A0000, 0x916A0004, 0x916A0008, 0x916A000C,  # stw r11(=0),0..12(r10)        header copy = 0
    0x60000000))                                     # nop


def resources_shadow_map_pef(old: bytes) -> bytes:
    """Disinfectant A-09 transform on the Resources fragment bytes (original or after D5): 14 words, no growth."""
    if hashlib.sha256(old).hexdigest() not in (RESOURCES_SHA256, RESOURCES_D5_SHA256):
        raise ValueError("Resources is not the known D11E4 original or its D5 form; refusing the shadow-map fix")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    at = code_off + RESOURCES_SHADOW_STORES
    if old[at : at + len(RESOURCES_SHADOW_OLD)] != RESOURCES_SHADOW_OLD:
        raise ValueError("unexpected NewFile bytes at the shadow-map stores")
    new = bytearray(old)
    new[at : at + len(RESOURCES_SHADOW_NEW)] = RESOURCES_SHADOW_NEW
    return bytes(new)


def install_resources_shadow_map(img: bytearray) -> dict:
    """Disinfectant full scan (A-09, closure pass 2026-12-08): Resources' NewFile builds every open file's
    classic in-memory ("shadow") resource map as a 0x38-byte NewHandleSys block with refNum, next map and
    attributes set, typeListOffset = 0, nameListOffset = 0 and 0xFFFF (an empty type list's count - 1) at +28,
    and leaves the 16-byte header copy uninitialised. On 7.5.5 the in-memory map is the file's real map, with
    typeListOffset 28. Programs that walk the map themselves from TopMapHndl (Disinfectant) take the
    uninitialised header as the type count and scan heap memory; whether they fault depends on heap layout.
    The fix stores typeListOffset 28 and nameListOffset 30 and zeroes the header copy, so every shadow map is
    a valid empty map. D11E4's own shadow-map code reads only the next-map field (RsrcShadow_Check,
    RsrcShadow_DoubleCheck, RecreateShadow)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, RESOURCES_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = resources_shadow_map_pef(old)
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    return {"id": "A09-Resources-NewFile-valid-empty-shadow-map", "file": ent.path, "size": len(new),
            "stores": f"code+0x{RESOURCES_SHADOW_STORES:x}..+0x{RESOURCES_SHADOW_STORES + 0x34:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


def pidata_encode(image: bytes) -> bytes:
    """Encode bytes as a PEF pattern-initialized data stream: Zero runs (8 bytes or more) and BlockCopy for
    the rest. pef_dump.unpack_pidata(pidata_encode(x), len(x)) == x."""
    def op(code: int, count: int) -> bytes:
        if 0 < count < 32:
            return bytes([code << 5 | count])
        groups = []
        while True:
            groups.append(count & 0x7F)
            count >>= 7
            if not count:
                break
        groups.reverse()
        return bytes([code << 5]) + bytes(g | 0x80 for g in groups[:-1]) + bytes([groups[-1]])
    out, i, lit = bytearray(), 0, bytearray()
    while i < len(image):
        j = i
        while j < len(image) and image[j] == 0:
            j += 1
        if j - i >= 8:
            if lit:
                out += op(1, len(lit)) + lit
                lit = bytearray()
            out += op(0, j - i)
            i = j
        else:
            lit.append(image[i])
            i += 1
    if lit:
        out += op(1, len(lit)) + lit
    return bytes(out)


def pef_replace_last_pidata(pef: bytes, image: bytes) -> bytes:
    """Re-encode the pattern-initialized data section (which must be the last section stored in the file)
    from its new initialized image; totalSize (zero-filled tail) is kept."""
    nsec = struct.unpack(">H", pef[32:34])[0]
    di = [i for i in range(nsec) if pef[40 + 28 * i + 24] == 2][0]
    h = 40 + 28 * di
    total, unpacked, packed, off = struct.unpack(">IIII", pef[h + 8 : h + 24])
    if len(image) != unpacked:
        raise ValueError("new data image must keep the initialized size")
    if any(struct.unpack(">I", pef[40 + 28 * i + 20 : 40 + 28 * i + 24])[0] > off for i in range(nsec)):
        raise ValueError("data section is not the last section in the file")
    enc = pidata_encode(image)
    out = bytearray(pef[:off]) + enc
    struct.pack_into(">I", out, h + 16, len(enc))
    return bytes(out)


WINDOWS_PATH = ":System Libraries:Windows:Windows"
WINDOWS_B2S_SHA256 = "8770c5ad17df46b658e3b63e76d985e6daff582a390400cf8c8c903952f92241"   # after the F-23 patches
WINDOWS_TOC = 0x644                   # data-section offset of the TOC (HideLayer transition vector word 1)
WINDOWS_DEAD_RANGE_DISP = 0x8E90      # the two new data words (low, high) at TOC + this (68kExceptionVectors)
# (site, replaced words, dead target, live target, port load, scratch): each site branches to a stub that
# repeats the replaced words, loads the window's port from its WindowData and skips the window if the port
# lies in [low, high).
WINDOWS_DEAD_SITES = (
    ("TerminateAction",         0x09F8, "8121003881490008", 0x0A44, 0x09FC, (10, 9), 11),
    ("ShowHideLayer-hide-loop", 0x36AC, "8061003c4800fb81", 0x36FC, 0x36B0, (12, 3), 11),
    ("CalculateLayerAggregate", 0x31B4, "80c1003c80e60008", 0x31E4, 0x31BC, (7, 6), 11),
    ("SET_NextWindowData-next", 0x59E0, "81410058816a0008", 0x5A04, 0x59E8, (11, 10), 9),
    ("SET_NextWindowData-nil",  0x59F4, "8061005880830008", 0x5A04, 0x59FC, (4, 3), 5),
    ("GET_NextWindowData-valid", 0x5958, "80610058480000d5", 0x594C, 0x595C, (12, 3), 11),
)


def _windows_dead_stub(stub: int, first_word: int, port: tuple[int, int], tmp: int, dead: int, live: int,
                       disp: int) -> bytes:
    """The replaced first word, then: port = WindowData+8; if low <= port < high goto dead else goto live.
    low/high are at r2 + disp (+4), beyond a 16-bit displacement, so each is addis + lwz."""
    preg, wreg = port
    ha = lambda d: ((d + 0x8000) >> 16) & 0xFFFF            # noqa: E731
    w = [first_word, _ppc("lwz", preg, 8, wreg)]
    for k, cond in ((0, 0x41800000), (4, 0x40800000)):       # blt live (low); bge live (high)
        w += [0x3C000000 | tmp << 21 | 2 << 16 | ha(disp + k), _ppc("lwz", tmp, (disp + k) & 0xFFFF, tmp),
              0x7C000040 | preg << 16 | tmp << 11]           # addis tmp,r2,ha; lwz tmp,lo(tmp); cmplw port,tmp
        w.append(cond)                                       # target filled below
    w.append(_ppc_branch(stub + 4 * len(w), dead, False))
    live_at = stub + 4 * len(w)
    w.append(_ppc_branch(live_at, live, False))
    for i in (5, 9):
        w[i] |= (live_at - (stub + 4 * i)) & 0xFFFC
    return b"".join(struct.pack(">I", x) for x in w)


def windows_dead_stack_pef(old: bytes) -> tuple[bytes, int, list[dict]]:
    """FBB-11 (option B, owner 2026-12-08) transform on Windows after the F-23 patches.
    Returns (new_pef, dead_range_data_offset, sites)."""
    if hashlib.sha256(old).hexdigest() != WINDOWS_B2S_SHA256:
        raise ValueError("Windows is not the known F-23-patched D11E4 form; refusing the FBB-11 patch")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    for name, site, words, *_ in WINDOWS_DEAD_SITES:
        if old[code_off + site : code_off + site + 8] != bytes.fromhex(words):
            raise ValueError(f"unexpected Windows bytes at {name} (code+0x{site:x})")
    new, slot = pef_grow_data_zero_fill(old, 8)
    if slot - WINDOWS_TOC != WINDOWS_DEAD_RANGE_DISP:
        raise ValueError(f"dead-range slot data+0x{slot:x} is not TOC+0x{WINDOWS_DEAD_RANGE_DISP:x}")
    code_len = struct.unpack(">I", new[40 + 8 : 40 + 12])[0]
    blobs, at, sites = [], code_len, []
    for name, site, words, dead, live, port, tmp in WINDOWS_DEAD_SITES:
        first = struct.unpack(">I", bytes.fromhex(words[:8]))[0]
        blob = _windows_dead_stub(at, first, port, tmp, dead, live, WINDOWS_DEAD_RANGE_DISP)
        blobs.append(blob)
        sites.append({"site": name, "at": f"code+0x{site:x}", "stub": f"code+0x{at:x}"})
        at += len(blob)
    new, start = pef_grow_code_section(new, b"".join(blobs))
    if start != code_len:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    at = start
    for (name, site, *_), blob in zip(WINDOWS_DEAD_SITES, blobs):
        struct.pack_into(">I", out, code_off + site, _ppc_branch(site, at, False))
        at += len(blob)
    return bytes(out), slot, sites


def install_windows_dead_stack_windows(img: bytearray) -> dict:
    """FBB-11 (MacDraw Pro Cancel crash, owner 2026-12-08: option B). MacDraw Pro keeps a DialogRecord in a
    68K stack frame and quits with it linked; the native ExitToShell path reuses that stack before any
    Window Manager cleanup, so ShowHideLayer, CalculateLayerAggregate, TerminateAction and
    SET/GET_NextWindowData read (and SET_NextWindowData writes) native frames. Windows gets a zero-filled
    [low, high) range in its data and skips every window whose port lies in it at those six places;
    68kExceptionVectors sets the range to the quitting application's task stack at ExitToShell and at the
    68K exception exit. While the range is zero (every application that has not started to quit),
    Windows behaves as before."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, WINDOWS_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, slot, sites = windows_dead_stack_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Windows grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "FBB-11-Windows-skip-dead-stack-windows", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "dead_range": f"data+0x{slot:x}", "sites": sites,
            "sha256": hashlib.sha256(new).hexdigest()}


PSMOTHERBOARD_PATH = ":Hardware Support:PSMotherboard"
PSMOTHERBOARD_GOSSAMER_SHA256 = "e803f28586e3ab5d0af2c5dc317109825411755a3f344612df07af00f973e9aa"  # after F-15A/F-21/F-22
PSMOTHERBOARD_BOX0_STORE = 0x6CEC     # notificationHandler: no root "compatible" match -> box = 0
PSMOTHERBOARD_BOX0_OLD = bytes.fromhex("38c20a38" "38e00000" "90e60000")   # addi r6,r2,0xA38; li r7,0; stw r7,0(r6)
PSMOTHERBOARD_RESUME = 0x6CF8         # correctDeviceTree(root) follows the box store
PSMOTHERBOARD_GOSSAMER_NAME = b"AAPL,Gossamer\0"
# TheFamilyDescription (data +0x5F0): family name, then 5 Str31 machine names that DFM matches against the
# root "compatible" before it loads the family; the AAPL,7300 entry (no 7300 runs the Gossamer image) is
# replaced with AAPL,Gossamer.
PSMOTHERBOARD_FAMILY_7300 = 0x6B0
PSMOTHERBOARD_FAMILY_7300_OLD = b"\x09AAPL,7300".ljust(32, b"\0")


def _psmotherboard_gossamer_stub(stub: int) -> bytes:
    """Compare the root "compatible" buffer (first string, at 0x40(r1)) with "AAPL,Gossamer"; box 4 on a
    match, else box 0 as before; then resume at correctDeviceTree. The name is stored inline after a bl."""
    name = PSMOTHERBOARD_GOSSAMER_NAME + b"\0" * (-len(PSMOTHERBOARD_GOSSAMER_NAME) % 4)
    after = 8 + len(name)                                     # code offset (from stub) of mflr r4
    w = [_ppc("addi", 3, 1, 0x40), _ppc_branch(stub + 4, stub + after, True)]
    head = b"".join(struct.pack(">I", x) for x in w) + name
    loop = after + 8
    body = [
        0x7C8802A6,                                           # mflr r4          -> name
        _ppc("li", 7, 0),                                     # li r7,0          box 0 unless matched
        0x88A30000, 0x88C40000,                               # loop: lbz r5,0(r3); lbz r6,0(r4)
        0x7C053000,                                           # cmpw r5,r6
        0x40820000 | 0x18,                                    # bne done (+0x18: the box store)
        _ppc("cmpwi", 6, 0),                                  # end of name?
        _ppc("addi", 3, 3, 1), _ppc("addi", 4, 4, 1),
        0x40820000 | ((loop - (after + 0x24)) & 0xFFFC),      # bne loop
        _ppc("li", 7, 4),                                     # match: box 4 (the type the G3 had as "AAPL,7200")
        _ppc("addi", 6, 2, 0xA38), _ppc("stw", 7, 0, 6),      # done: box = r7
    ]
    body.append(_ppc_branch(stub + after + 4 * len(body), PSMOTHERBOARD_RESUME, False))
    return head + b"".join(struct.pack(">I", x) for x in body)


def psmotherboard_gossamer_pef(old: bytes) -> tuple[bytes, int]:
    """G3 identity (option B, owner 2026-12-08) transform on the Gossamer-patched PSMotherboard.
    Returns (new_pef, stub_offset_in_code)."""
    if hashlib.sha256(old).hexdigest() != PSMOTHERBOARD_GOSSAMER_SHA256:
        raise ValueError("PSMotherboard is not the known Gossamer-patched form; refusing the G3 identity patch")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    at = code_off + PSMOTHERBOARD_BOX0_STORE
    if old[at : at + 12] != PSMOTHERBOARD_BOX0_OLD:
        raise ValueError("unexpected notificationHandler bytes at the box-0 store")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    nsec = struct.unpack(">H", old[32:34])[0]
    di = [i for i in range(nsec) if old[40 + 28 * i + 24] == 2][0]
    unpacked = struct.unpack(">I", old[40 + 28 * di + 12 : 40 + 28 * di + 16])[0]
    data = bytearray(pef_dump.section_image(old, di)[:unpacked])
    slot = PSMOTHERBOARD_FAMILY_7300
    if data[slot : slot + 32] != PSMOTHERBOARD_FAMILY_7300_OLD:
        raise ValueError("unexpected TheFamilyDescription entry for AAPL,7300")
    name = PSMOTHERBOARD_GOSSAMER_NAME.rstrip(b"\0")
    data[slot : slot + 32] = (bytes([len(name)]) + name).ljust(32, b"\0")
    probe = _psmotherboard_gossamer_stub(0)
    grown, stub = pef_grow_code_section(old, b"\0" * len(probe))
    new = bytearray(grown)
    new[code_off + stub : code_off + stub + len(probe)] = _psmotherboard_gossamer_stub(stub)
    struct.pack_into(">I", new, at, _ppc_branch(PSMOTHERBOARD_BOX0_STORE, stub, False))
    new = bytearray(pef_replace_last_pidata(bytes(new), bytes(data)))
    if pef_dump.section_image(bytes(new), di)[:unpacked] != bytes(data):
        raise AssertionError("re-encoded PSMotherboard data does not unpack to the patched image")
    return bytes(new), stub


def install_psmotherboard_gossamer_compatible(img: bytearray) -> dict:
    """Beige G3 identity (option B, owner 2026-12-08). D11E4's PSMotherboard notificationHandler reads the
    root "compatible" and compares its first string (CStrCmp) with AAPL,9500/8500/7500/7300/7200 (box 1, 2,
    3, 4, 4); anything else gives box 0 and "IO System startup failure" (F-10). The Gossamer shim used to
    rename the root to "AAPL,7200", so Gestalt and every later reader saw a Power Mac 7200. With this patch
    the board keeps its own root "compatible": PSMotherboard's family description (which DFM matches before it
    loads the family) lists "AAPL,Gossamer" in place of "AAPL,7300", and notificationHandler also accepts
    "AAPL,Gossamer" as box 4, the type the G3 already ran as. Gossamer image only; the full fix is a project motherboard expert (B4)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, PSMOTHERBOARD_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, stub = psmotherboard_gossamer_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"PSMotherboard grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "G3-PSMotherboard-accept-AAPL-Gossamer", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "branch": f"code+0x{PSMOTHERBOARD_BOX0_STORE:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


AELIB_PATH = ":System Libraries:AppleEventsBundle:AppleEventsLib"
AELIB_SHA256 = "c78dda584b9e8ef63a4c7a7756146593b79b8f6c1183ce34689fccba37062880"   # D11E4 original
AELIB_STUB_CHECK = 0x5C00          # _eCAEInstallCoercionHandler: bne cr1 (existing entry is not our stub)
AELIB_ALLOCATE_PATH = 0x5C40       # ... AEAllocate('thnk', 0, 12): new record, then AEInstallDefaultCoercion


def aelib_coercion_fix_pef(old: bytes) -> bytes:
    """AppleEventsLib transform (one word): an existing default coercion that is not CAEStubCoercionHandler
    takes the allocate-and-install path instead of the ClassicDataModel.c:942 assert and the write
    through that entry's refcon."""
    if hashlib.sha256(old).hexdigest() != AELIB_SHA256:
        raise ValueError("AppleEventsLib is not the known D11E4 original; refusing the coercion fix")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    at = code_off + AELIB_STUB_CHECK
    if old[at : at + 4] != bytes.fromhex("40860008"):
        raise ValueError("unexpected CAEInstallCoercionHandler stub check")
    new = bytearray(old)
    struct.pack_into(">I", new, at, 0x40860000 | ((AELIB_ALLOCATE_PATH - AELIB_STUB_CHECK) & 0xFFFC))   # bne cr1,allocate
    return bytes(new)


def install_aelib_coercion_fix(img: bytearray) -> dict:
    """MacDraw Pro second launch (2026-12-03, owner-approved): D11E4's CAEInstallCoercionHandler (the classic
    AEInstallCoercionHandler), finding an existing default coercion for (from, to), assumed it was its own
    classic stub and wrote the new handler record {handler, refcon, flag} through that entry's refcon. For
    the Blue Box's native 'alis' -> 'fss ' coercion the refcon is NIL, so MacDraw's install wrote over 68K
    low memory $0000-$0008 and destroyed the bus-error vector. Now the application's handler replaces the
    entry with a new record, as AEInstallCoercionHandler does on System 7.5.5. AEDataModel's tables are per
    CFM context and every classic application has its own context (VERIFIED: INIT_AEDataModel runs at each
    launch), so the replacement ends with the application."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, AELIB_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = aelib_coercion_fix_pef(old)
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    return {"id": "AE-CAEInstallCoercionHandler-nonstub-entry", "file": ent.path, "size": len(new),
            "patch": f"code+0x{AELIB_STUB_CHECK:x}: bne cr1 -> code+0x{AELIB_ALLOCATE_PATH:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


MIXEDMODE_PATH = ":System Libraries:68kEnvironment:MixedMode"
MIXEDMODE_SHA256 = "76d299be8556c8b2aaec0cdac12f0c63d36c012ad219959799994075b68addf2"   # D11E4 original
MIXEDMODE_FILL = bytes.fromhex("ccccccccdddddddddeadbeef")   # data+0xF4: debug fill words


def install_mixedmode_zero_fill(img: bytearray) -> dict:
    """D4 (MacDraw Pro first launch, owner-approved 2026-12-03): D11E4's MixedMode fills the words just
    below the stack pointer with debug patterns 0xCCCCCCCC (68K -> native switch) and 0xDDDDDDDD /
    0xDEADBEEF (native -> 68K). The Blue Box's 68K stack is that stack, so a classic program that reads a
    function result its callee never wrote gets 0xCCCCCCCC (MacDraw Pro: _HGetState on it). The three
    words are only ever stored as fill, never compared; they become 0. They are stored literally in the
    pattern-initialized data, so the 12 bytes change in place."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, MIXEDMODE_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    if hashlib.sha256(old).hexdigest() != MIXEDMODE_SHA256:
        raise ValueError("MixedMode is not the known D11E4 original; refusing the D4 fill change")
    if old.count(MIXEDMODE_FILL) != 1:
        raise ValueError("MixedMode debug fill not found exactly once")
    at = old.index(MIXEDMODE_FILL)
    new = old[:at] + bytes(len(MIXEDMODE_FILL)) + old[at + len(MIXEDMODE_FILL):]
    write_fork(img, vol, ent.d_exts, new + bytes(ent.d_py_len - len(new)))
    return {"id": "D4-MixedMode-zero-debug-fill", "file": ent.path, "file_offset": f"0x{at:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


def _fragment_toc(pef: bytes) -> int:
    """Data-section offset of a fragment's TOC: word 1 of any of its own exported transition vectors."""
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    loader = pef_dump.parse_pef(pef)
    tv = [e for e in loader["exports"] if e["class"] == "tvect" and e["section"] == 1]
    if not tv:
        raise ValueError("fragment exports no transition vector of its own")
    data = pef_dump.section_image(pef, 1)
    return struct.unpack(">I", data[tv[0]["value"] + 4 : tv[0]["value"] + 8])[0]


def pef_nil_out_guard(old: bytes, entry: int, regs: tuple[int, ...]) -> tuple[bytes, int, int]:
    """Make the function at code+`entry` treat NIL output-pointer arguments (in `regs`) as pointers to
    private zero-initialized scratch words (data section grown by 4 bytes per register), so its stores
    through them no longer land on 68K low memory $0000. The first instruction (mflr r0) becomes a
    branch to a stub that substitutes the pointers and continues at entry+4. The stub is 8 words for
    two registers, keeping the container 16-byte aligned. Returns (new_pef, stub_code_offset, scratch_data_offset)."""
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[entry : entry + 4] != bytes.fromhex("7c0802a6"):
        raise ValueError(f"code+0x{entry:x} does not start with mflr r0")
    toc = _fragment_toc(old)
    new, slot = pef_grow_data_zero_fill(old, 4 * len(regs))
    words: list[int] = []
    for i, reg in enumerate(regs):
        words += [_ppc("cmpwi", reg, 0), 0x40820008, _ppc("addi", reg, 2, slot + 4 * i - toc)]   # bne +8
    stub = len(code)
    words.append(0x7C0802A6)                                                  # mflr r0 (replaced)
    words.append(_ppc_branch(stub + 4 * len(words), entry + 4, False))
    new, at = pef_grow_code_section(new, b"".join(struct.pack(">I", w) for w in words))
    if at != stub:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + entry, _ppc_branch(entry, stub, False))
    return bytes(out), stub, slot


TEXTCOMMON_PATH = ":System Libraries:TextCommon"
TEXTCOMMON_SHA256 = "c2900ff6bf387d0840ccc077387ce718b7f7a2d10a3e5bd37b9a10f9a1d9bb8a"   # D11E4 original
TEXTCOMMON_VERIFY_SCRIPT_INFO = 0x208    # VerifyScriptInfoParams(ctx, script, lang, region, font, *lang, *script)


def install_textcommon_nil_out_guard(img: bytearray) -> dict:
    """D4 (owner-approved 2026-12-03): TextCommon's VerifyScriptInfoParams stores its results through its
    two output pointers (r8, r9) unconditionally. RevertLocaleIdentifierToScriptInfo passes NIL for the
    ones its caller did not ask for, so every application launch wrote a zero halfword onto 68K low memory
    $0000 (VERIFIED, DingusPPC store watch). NIL outputs now go to private scratch words."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, TEXTCOMMON_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    if hashlib.sha256(old).hexdigest() != TEXTCOMMON_SHA256:
        raise ValueError("TextCommon is not the known D11E4 original; refusing the NIL-output guard")
    new, stub, slot = pef_nil_out_guard(old, TEXTCOMMON_VERIFY_SCRIPT_INFO, (8, 9))
    if len(new) > ent.d_py_len:
        raise ValueError(f"TextCommon grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D4-TextCommon-VerifyScriptInfoParams-nil-outputs", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "scratch": f"data+0x{slot:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


MENUSBUNDLE_PATH = ":System Libraries:MenusBundle"
MENUSBUNDLE_SHA256 = "5cce5056560c4a2bf4d44e6edc1fb582afded65dbc4022f1b346c58a45eb931c"   # D11E4 original
MENUS_MEMBER = 1                         # cfrg member 'Menus': data-fork offset 0x1F0, length 0x1FF90
MENUS_PT_IN_MENUS = 0xF1E0               # _ePtInMenus(pt, MenuRef *menu, short *item)


def _cfrg_members(rsrc: bytes) -> tuple[int, list[tuple[int, int, int]]]:
    """Locate 'cfrg' 0 in a resource fork. Returns (body_offset_in_fork, [(member_offset_in_fork,
    data_fork_offset, length), ...]) for in-place editing."""
    doff, moff, _, mlen = struct.unpack(">IIII", rsrc[:16])
    m = rsrc[moff : moff + mlen]
    tlo = struct.unpack(">H", m[24:26])[0]
    for k in range(struct.unpack(">H", m[tlo : tlo + 2])[0] + 1):
        t, _, ro = struct.unpack(">4sHH", m[tlo + 2 + 8 * k : tlo + 10 + 8 * k])
        if t != b"cfrg":
            continue
        rid, _, attr_off = struct.unpack(">hhI", m[tlo + ro : tlo + ro + 8])
        if rid != 0:
            raise ValueError("expected cfrg 0")
        body = doff + (attr_off & 0xFFFFFF) + 4
        members, p = [], body + 32
        for _ in range(struct.unpack(">I", rsrc[body + 28 : body + 32])[0]):
            off, ln = struct.unpack(">II", rsrc[p + 24 : p + 32])
            members.append((p, off, ln))
            p += struct.unpack(">H", rsrc[p + 40 : p + 42])[0]
        return body, members
    raise ValueError("no cfrg resource")


def install_menus_nil_out_guard(img: bytearray) -> dict:
    """D4 (owner-approved 2026-12-03): Menus' PtInMenus stores the menu and item it finds through its two
    output pointers, and its caller passes NIL for the item, so menu tracking wrote item numbers (0-3)
    onto 68K low memory $0000 (VERIFIED, DingusPPC store watch, code+0xF460). NIL outputs now go to
    private scratch words. Menus is member 1 of the MenusBundle file, so the members after it move down
    by the 32 bytes it grows, and the cfrg offsets and length are updated in place."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, MENUSBUNDLE_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    rsrc = bytearray(read_fork(img, vol, ent.r_exts, ent.r_lg_len))
    if hashlib.sha256(old).hexdigest() != MENUSBUNDLE_SHA256:
        raise ValueError("MenusBundle is not the known D11E4 original; refusing the NIL-output guard")
    _, members = _cfrg_members(bytes(rsrc))
    _, m_off, m_len = members[MENUS_MEMBER]
    frag = old[m_off : m_off + m_len]
    new_frag, stub, slot = pef_nil_out_guard(frag, MENUS_PT_IN_MENUS, (4, 5))
    grow = len(new_frag) - len(frag)
    if grow % 16:
        raise AssertionError("Menus member must grow by a multiple of 16 bytes")
    new = old[:m_off] + new_frag + old[m_off + m_len :]
    if len(new) > ent.d_py_len:
        raise ValueError(f"MenusBundle grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    for k, (p, off, ln) in enumerate(members):
        if k == MENUS_MEMBER:
            struct.pack_into(">I", rsrc, p + 28, ln + grow)
        elif off > m_off:
            struct.pack_into(">I", rsrc, p + 24, off + grow)
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    write_fork(img, vol, ent.r_exts, bytes(rsrc) + bytes(ent.r_py_len - len(rsrc)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D4-Menus-PtInMenus-nil-outputs", "file": ent.path, "old_size": len(old), "new_size": len(new),
            "member": f"Menus (data fork +0x{m_off:x})", "stub": f"code+0x{stub:x}", "scratch": f"data+0x{slot:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


MENUSBUNDLE_D4_SHA256 = "d8f05dbe44fbba474dfce36c70af7fc589a7713398db1c251531c542b0ef92ae"   # D11E4 + D4 guard
MENUS_GETMENU_NIL_PROC = 0x13208         # _eGetMenu: beq <skip> when the 'MENU' resource's menuProc word is 0
MENUS_GETMENU_INSTALL = 0x132A4          # _eGetMenu: InstallMenuDefinitions(menu, 'MDEF', id, 0)
MENUS_NEWMENU_SITE = 0x12FC4             # _eNewMenu: lwz r3,0x38(r1) (menu), before SetMenuItemText(menu, 0, title)
MENUS_INSTALL_MENU_DEFINITIONS = 0x948   # InstallMenuDefinitions(menu, defType, defID, 0): menuProc = def handle


def _menus_newmenu_stub(stub: int) -> bytes:
    """NewMenu's menu gets the standard menu definition the way GetMenu gives it to an MDEF 0 menu:
    InstallMenuDefinitions(menu, 'MDEF', 0, 0), then r3 = menu (the replaced instruction). 16 words."""
    w = [0x7C0802A6, 0x90010008, 0x9421FFC0,              # mflr r0; stw r0,8(r1); stwu r1,-0x40(r1)
         0x80610078,                                      # lwz r3,0x78(r1)  (caller's 0x38(r1): the menu)
         0x3C804D44, 0x60844546,                          # lis r4,'MD'; ori r4,r4,'EF'
         0x38A00000, 0x38C00000,                          # li r5,0; li r6,0
         _ppc_branch(stub + 32, MENUS_INSTALL_MENU_DEFINITIONS, True),
         0x80610078,                                      # lwz r3,0x78(r1)
         0x38210040, 0x80010008, 0x7C0803A6, 0x4E800020]  # addi r1,r1,0x40; lwz r0,8(r1); mtlr r0; blr
    w += [0x60000000] * (16 - len(w))
    return b"".join(struct.pack(">I", x) for x in w)


def menus_mdef0_menuproc_pef(frag: bytes) -> tuple[bytes, int]:
    """FBB-5 transform on the (D4-guarded) Menus fragment. Returns (new_fragment, newmenu_stub_code_offset)."""
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(frag, 0)
    if code[MENUS_GETMENU_NIL_PROC - 12 : MENUS_GETMENU_NIL_PROC + 8] != bytes.fromhex(
            "90a1004c80c1004c28060000418200b88061004c"):
        raise ValueError("unexpected _eGetMenu bytes at the menuProc == 0 test")
    if code[MENUS_GETMENU_INSTALL : MENUS_GETMENU_INSTALL + 0x18] != bytes.fromhex(
            "80610038a8a1004c388045463c844d4438c000004bfed691"):
        raise ValueError("unexpected _eGetMenu bytes at the InstallMenuDefinitions call")
    if code[MENUS_NEWMENU_SITE : MENUS_NEWMENU_SITE + 20] != bytes.fromhex("80610038388000007c84073480a1005c480055a1"):
        raise ValueError("unexpected _eNewMenu bytes before SetMenuItemText")
    if code[MENUS_INSTALL_MENU_DEFINITIONS : MENUS_INSTALL_MENU_DEFINITIONS + 12] != bytes.fromhex("7c0802a6900100089421ffb0"):
        raise ValueError("unexpected InstallMenuDefinitions prologue")
    stub = len(code)
    new, at = pef_grow_code_section(frag, _menus_newmenu_stub(stub))
    if at != stub:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + MENUS_GETMENU_NIL_PROC,
                     _ppc_bc(MENUS_GETMENU_NIL_PROC, MENUS_GETMENU_INSTALL, 0x41820000))
    struct.pack_into(">I", out, code_off + MENUS_NEWMENU_SITE, _ppc_branch(MENUS_NEWMENU_SITE, stub, True))
    return bytes(out), stub


def install_menus_mdef0_menuproc(img: bytearray) -> dict:
    """FBB-5 (owner-approved 2026-12-04, "GetMenu + NewMenu"): on System 7.5.5 a standard menu's menuProc is
    the handle of the System file's 'MDEF' 0 resource, both for GetMenu and for NewMenu. Copland's GetMenu
    skips InstallMenuDefinitions when the 'MENU' resource says MDEF 0 (menuProc word 0) and NewMenu never
    sets one, so menuProc stays nil. HyperCard 2.3 inserts only menus with a non-nil menuProc, so all its
    menus but Tools were missing ("No such menu."). GetMenu's menuProc == 0 branch now goes to its own
    InstallMenuDefinitions(menu, 'MDEF', 0, 0) call, and NewMenu makes the same call before setting the
    title. Copland's own menu code keeps drawing these menus natively (menuProc is its standard-definition
    handle, VERIFIED pixel-identical pull-downs). Runs after the D4 PtInMenus guard (same member)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, MENUSBUNDLE_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    rsrc = bytearray(read_fork(img, vol, ent.r_exts, ent.r_lg_len))
    if hashlib.sha256(old).hexdigest() != MENUSBUNDLE_D4_SHA256:
        raise ValueError("MenusBundle is not D11E4 + the D4 PtInMenus guard; refusing the FBB-5 menuProc fix")
    _, members = _cfrg_members(bytes(rsrc))
    _, m_off, m_len = members[MENUS_MEMBER]
    frag = old[m_off : m_off + m_len]
    new_frag, stub = menus_mdef0_menuproc_pef(frag)
    grow = len(new_frag) - len(frag)
    if grow % 16:
        raise AssertionError("Menus member must grow by a multiple of 16 bytes")
    new = old[:m_off] + new_frag + old[m_off + m_len :]
    if len(new) > ent.d_py_len:
        raise ValueError(f"MenusBundle grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    for k, (p, off, ln) in enumerate(members):
        if k == MENUS_MEMBER:
            struct.pack_into(">I", rsrc, p + 28, ln + grow)
        elif off > m_off:
            struct.pack_into(">I", rsrc, p + 24, off + grow)
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    write_fork(img, vol, ent.r_exts, bytes(rsrc) + bytes(ent.r_py_len - len(rsrc)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "FBB-5-Menus-GetMenu-NewMenu-MDEF0-menuProc", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "member": f"Menus (data fork +0x{m_off:x})",
            "getmenu": f"code+0x{MENUS_GETMENU_NIL_PROC:x} -> code+0x{MENUS_GETMENU_INSTALL:x}",
            "newmenu_stub": f"code+0x{stub:x}", "sha256": hashlib.sha256(new).hexdigest()}


MEMORY_PATH = ":System Libraries:Memory"
MEMORY_SHA256 = "04d02601ae7e2a072fec2f75c5cb89f4f60df538d8bc14fe2d1cf7c8e00ba175"   # D11E4 original
MEMORY_GET_HANDLE_HEAP = 0x4DF4          # GetHandleHeap(h, &heap, &block): every handle call's lookup
MEMORY_HELPERS = {"IsAddressInSysZone": 0x669C, "IsAddressInAppZone": 0x672C, "IsAddressInTempZone": 0x67BC,
                  "GetSystemZone": 0x10C18, "GetApplicationZone": 0x109AC, "GetTempZone": 0x10AF0,
                  "GetTheZone": 0x10D54, "FindInHeapTree": 0x5B90,
                  "LMGetApplZone": 0x16B00, "LMGetSysZone": 0x16B18,     # cross-fragment glue (LowMem)
                  "CurrentAddressSpaceID": 0x168F0}                         # cross-fragment glue (Kernel)
MEMORY_TOC = 0x1DC                       # data-section offset of the TOC
# (bl GetHandleHeap, error halfword at disp(r1), the function's own error-path continuation)
MEMORY_GHH_SITES = {
    "c_DisposeHandle": (0x12E8, 0x3C, 0x13BC), "c_GetHandleSize": (0x1554, 0x3C, 0x15A4),
    "c_SetHandleSize": (0x17F4, 0x3C, 0x1A38), "c_HandleZone": (0x1B60, 0x38, 0x1B6C),
    "c_ReallocHandle": (0x2010, 0x38, 0x21D8), "c_EmptyHandle": (0x38D4, 0x38, 0x3980),
    "c_SetHandleLock": (0x3AB4, 0x38, 0x3BFC), "c_SetHandlePurge": (0x3D34, 0x38, 0x3DB8),
    "c_MoveHandle": (0x3F70, 0x38, 0x4124), "c_SetResourceBit": (0x45D0, 0x38, 0x4640),
    "c_HGetState": (0x478C, 0x3A, 0x47F0), "c_HSetState": (0x4930, 0x38, 0x4AEC),
}
MEMORY_NOT_A_HANDLE = 1                  # private return code of the checked lookup (OSErrs are <= 0)


def _memory_checked_lookup(base: int, area_disp: int) -> bytes:
    """GetHandleHeap with a front check (r3 h, r4 &heap, r5 &block). h is a real handle when it lies in a
    zone (system / application / temp), FindInHeapTree gives the innermost heap containing it, and its
    master pointer p = *h passes: p == 0 (empty handle, left to GetHandleHeap), or p-0x10 .. p inside that
    heap, heap2 = h - *(p-4) is that heap (IsMasterPointer) or a heap inside it that contains h, and heap2's
    type is 3 or 7 (the test GetHandleHeap itself makes). The zones are the process's own (system, application,
    temp) and the classic ones in low memory (ApplZone, SysZone). A real handle tail-calls GetHandleHeap unchanged;
    anything else returns MEMORY_NOT_A_HANDLE with heap = TheZone, block = 0, touching nothing else.
    `area_disp` is the TOC displacement of the appended Kernel GetAreaFromAddress import."""
    w: list[int] = []
    fix: list[tuple[int, str, int]] = []                  # (index, kind, target) resolved below
    def at() -> int: return base + 4 * len(w)
    def bl(name: str) -> None: w.append(_ppc_branch(at(), MEMORY_HELPERS[name], True))
    def br(kind: str, label: str) -> None: fix.append((len(w), kind, label)); w.append(0)
    lab: dict[str, int] = {}
    w += [0x7C0802A6, 0x90010008, 0x9421FFB0,              # mflr r0; stw r0,8(r1); stwu r1,-0x50(r1)
          0x90610038, 0x9081003C, 0x90A10040]             # stw r3/r4/r5 -> 0x38/0x3c/0x40(r1)
    bl("IsAddressInSysZone"); w.append(0x2C030000); br("beq", "app")
    bl("GetSystemZone"); br("b", "zone")
    lab["app"] = at(); w.append(0x80610038); bl("IsAddressInAppZone"); w.append(0x2C030000); br("beq", "tmp")
    bl("GetApplicationZone"); br("b", "zone")
    lab["tmp"] = at(); w.append(0x80610038); bl("IsAddressInTempZone"); w.append(0x2C030000); br("beq", "lmappl")
    bl("GetTempZone"); br("b", "zone")
    # the classic zones (low memory ApplZone / SysZone): a classic application's partition heap is not one of
    # its Copland process's zones, but the Toolbox running in that process uses its handles
    for name, nxt in (("LMGetApplZone", "lmsys"), ("LMGetSysZone", "outzone")):
        lab["lmappl" if name == "LMGetApplZone" else "lmsys"] = at()
        bl(name); w += [0x80410014, 0x2C030000]; br("beq", nxt)          # lwz r2,0x14(r1); cmpwi r3,0
        w += [0x80E10038, 0x81030018, 0x7C074040]; br("blt", nxt)        # lwz r7,0x38(r1); lwz r8,0x18(r3); cmplw r7,r8
        w += [0x81030040, 0x7C074040]; br("bge", nxt)                    # lwz r8,0x40(r3); cmplw r7,r8
        if name == "LMGetApplZone":
            br("b", "zone")
    lab["zone"] = at()
    w += [0x7C641B78, 0x80610038]                         # mr r4,r3 (zone); lwz r3,0x38(r1) (h)
    bl("FindInHeapTree"); w.append(0x2C030000); br("beq", "fake")
    w += [0x7C661B78,                                     # mr r6,r3          heap
          0x80E10038,                                     # lwz r7,0x38(r1)   h
          0x81070000,                                     # lwz r8,0(r7)      p = *h
          0x2C080000]                                     # cmpwi r8,0
    br("beq", "real")
    w += [0x81260018, 0x81460040,                         # lwz r9,0x18(r6); lwz r10,0x40(r6)   heap bounds
          0x3968FFF0, 0x7C0B4840]                         # addi r11,r8,-0x10; cmplw r11,r9
    br("blt", "fake")
    w.append(0x7C085040); br("bge", "fake")               # cmplw r8,r10
    w += [0x8168FFFC, 0x7D6B3850,                         # lwz r11,-4(r8); subf r11,r11,r7     heap2 = h - off
          0x716C0003]                                     # andi. r12,r11,3
    br("bne", "fake")
    w.append(0x7C0B3040); br("beq", "type")               # cmplw r11,r6      heap2 == heap: IsMasterPointer
    w.append(0x7C0B4840); br("blt", "fake")               # cmplw r11,r9
    w.append(0x7C0B5040); br("bge", "fake")               # cmplw r11,r10
    w += [0x818B0018, 0x7C076040]; br("blt", "fake")      # lwz r12,0x18(r11); cmplw r7,r12
    w += [0x818B0040, 0x7C076040]; br("bge", "fake")      # lwz r12,0x40(r11); cmplw r7,r12
    lab["type"] = at()
    w += [0x898B001E, 0x2C0C0003]; br("beq", "real")      # lbz r12,0x1e(r11) (heap type); cmpwi r12,3
    w.append(0x2C0C0007); br("bne", "fake")               # cmpwi r12,7
    lab["real"] = at()
    w += [0x80610038, 0x8081003C, 0x80A10040,             # reload h, &heap, &block
          0x38210050, 0x80010008, 0x7C0803A6]             # addi r1,r1,0x50; lwz r0,8(r1); mtlr r0
    w.append(_ppc_branch(at(), MEMORY_GET_HANDLE_HEAP, False))
    # outside every zone of this process: Toolbox heaps shared between processes (window regions) are real
    # heaps here, so check the handle's own heap structurally: heap2 = h - *(p-4), 4-byte aligned, below h and
    # within 64 MB of it, type 3 or 7, and holding both h and p-0x10 .. p. (GetHandleHeap reads *h and *(p-4)
    # for every handle anyway; heap2's header is read only after those bounds checks.)
    lab["outzone"] = at()
    def mapped(addr_words: list[int]) -> None:            # r4 = address (addr_words); not in an area -> fake
        w.extend([0x80610048, *addr_words, 0x38A10044])    # lwz r3,0x48(r1) (space); ...; addi r5,r1,0x44 (&area)
        br("bl", "glue"); w.extend([0x80410014, 0x2C030000]); br("bne", "fake")
    bl("CurrentAddressSpaceID"); w += [0x80410014, 0x90610048]       # lwz r2,0x14(r1); stw r3,0x48(r1)
    w += [0x80E10038, 0x81070000, 0x2C080000]; br("beq", "real")      # lwz r7,0x38(r1); lwz r8,0(r7); cmpwi r8,0
    w += [0x710C0003]; br("bne", "fake")                              # andi. r12,r8,3
    mapped([0x3888FFFC])                                              # addi r4,r8,-4
    w += [0x80E10038, 0x81070000]                                     # reload h, p
    w += [0x8168FFFC, 0x7D6B3850, 0x716C0003]; br("bne", "fake")      # heap2 = h - *(p-4); andi. r12,r11,3
    w += [0x7C0B3840]; br("bge", "fake")                              # cmplw r11,r7       heap2 < h
    w += [0x7D8B3850, 0x3C000400, 0x7C0C0040]; br("bge", "fake")      # subf r12,r11,r7; lis r0,0x400; cmplw r12,r0
    w.append(0x9161004C)                                              # stw r11,0x4c(r1)
    mapped([0x7D645B78])                                              # mr r4,r11
    mapped([0x8081004C, 0x38840040])                                  # lwz r4,0x4c(r1); addi r4,r4,0x40
    w += [0x80E10038, 0x81070000, 0x8161004C]                         # reload h, p, heap2
    w += [0x898B001E, 0x2C0C0003]; br("beq", "outbounds")             # lbz r12,0x1e(r11); cmpwi r12,3
    w += [0x2C0C0007]; br("bne", "fake")                              # cmpwi r12,7
    lab["outbounds"] = at()
    w += [0x812B0018, 0x814B0040, 0x7C074840]; br("blt", "fake")      # lwz r9,0x18(r11); lwz r10,0x40(r11); cmplw r7,r9
    w += [0x7C075040]; br("bge", "fake")                              # cmplw r7,r10
    w += [0x3968FFF0, 0x7C0B4840]; br("blt", "fake")                  # addi r11,r8,-0x10; cmplw r11,r9
    w += [0x7C085040]; br("bge", "fake")                              # cmplw r8,r10
    br("b", "real")
    lab["fake"] = at()
    bl("GetTheZone")
    w += [0x8081003C, 0x90640000,                         # lwz r4,0x3c(r1); stw r3,0(r4)       heap = TheZone
          0x38000000, 0x80A10040, 0x90050000,             # li r0,0; lwz r5,0x40(r1); stw r0,0(r5)  block = 0
          0x38600000 | MEMORY_NOT_A_HANDLE,               # li r3,1
          0x38210050, 0x80010008, 0x7C0803A6, 0x4E800020]
    lab["glue"] = at()                                    # cross-fragment call through the new TOC slot
    w += [0x81820000 | (area_disp & 0xFFFF), 0x90410014,  # lwz r12,disp(r2); stw r2,0x14(r1)
          0x800C0000, 0x804C0004, 0x7C0903A6, 0x4E800420] # lwz r0,0(r12); lwz r2,4(r12); mtctr r0; bctr
    bo = {"beq": 0x41820000, "bne": 0x40820000, "blt": 0x41800000, "bge": 0x40800000}
    for i, kind, label in fix:
        here = base + 4 * i
        if kind in ("b", "bl"):
            w[i] = _ppc_branch(here, lab[label], kind == "bl")
        else:
            w[i] = _ppc_bc(here, lab[label], bo[kind])
    w += [0x60000000] * (-len(w) % 4)
    return b"".join(struct.pack(">I", x) for x in w)


def _memory_site_stub(stub: int, site: int, err_disp: int, exit_to: int) -> bytes:
    """Replaces the caller's `sth r3,err(r1)` after the lookup: a real handle stores the lookup's result and
    continues; MEMORY_NOT_A_HANDLE stores noErr and leaves through the function's own error-path
    continuation (outputs stay at their zero initial values). 8 words."""
    sth = 0xB0610000 | err_disp
    w = [0x2C030000 | MEMORY_NOT_A_HANDLE,                # cmpwi r3,1
         _ppc_bc(stub + 4, stub + 16, 0x41820000),        # beq not_a_handle
         sth,                                             # sth r3,err(r1)
         _ppc_branch(stub + 12, site + 12, False),        # b back
         0x38600000, sth,                                 # not_a_handle: li r3,0; sth r3,err(r1)
         _ppc_branch(stub + 24, exit_to, False),
         0x60000000]
    return b"".join(struct.pack(">I", x) for x in w)


def memory_handle_check_pef(old: bytes) -> tuple[bytes, int]:
    """FBB-5 transform on the Memory fragment. Returns (new_pef, checked_lookup_code_offset)."""
    if hashlib.sha256(old).hexdigest() != MEMORY_SHA256:
        raise ValueError("Memory is not the known D11E4 original; refusing the FBB-5 handle check")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    for name, (site, err, exit_to) in MEMORY_GHH_SITES.items():
        want = struct.pack(">III", _ppc_branch(site, MEMORY_GET_HANDLE_HEAP, True), 0x60000000, 0xB0610000 | err)
        if code[site : site + 12] != want:
            raise ValueError(f"unexpected {name} bytes at its GetHandleHeap call")
    if _fragment_toc(old) != MEMORY_TOC:
        raise ValueError("unexpected Memory TOC")
    new, slot, _ = pef_append_import(pef_loader_last(old), "Kernel", "GetAreaFromAddress")
    lookup = len(code)
    body = _memory_checked_lookup(lookup, slot - MEMORY_TOC)
    stubs = b""
    sites = list(MEMORY_GHH_SITES.values())
    for k, (site, err, exit_to) in enumerate(sites):
        stubs += _memory_site_stub(lookup + len(body) + 32 * k, site, err, exit_to)
    new, at = pef_grow_code_section(new, body + stubs)
    if at != lookup:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    for k, (site, err, exit_to) in enumerate(sites):
        stub = lookup + len(body) + 32 * k
        struct.pack_into(">I", out, code_off + site, _ppc_branch(site, lookup, True))
        struct.pack_into(">I", out, code_off + site + 8, _ppc_branch(site + 8, stub, False))
    return bytes(out), lookup


def install_memory_handle_check(img: bytearray) -> dict:
    """FBB-5 (owner-approved 2026-12-04, "GetHandleHeap check"): HyperCard 2.3 builds fake handles for its
    definition procedures (windowDefProc = address of a global that points at a routine descriptor), and
    Copland's Window Manager calls HGetState/HLock/HSetState on windowDefProc. System 7.5.5's Memory Manager
    does not validate handles; Copland's debug Memory library looks the block up (GetHandleHeap ->
    IsHandleFree reads the master-pointer block header) and faults on the fake handle. Before the lookup,
    each of the 12 handle calls now checks that the handle is a real master pointer of a real heap; if it is
    not, the call does nothing and returns noErr (HGetState returns 0, GetHandleSize 0, HandleZone TheZone)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, MEMORY_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, lookup = memory_handle_check_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Memory grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "FBB-5-Memory-GetHandleHeap-real-handle-check", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "lookup": f"code+0x{lookup:x}", "sites": len(MEMORY_GHH_SITES),
            "sha256": hashlib.sha256(new).hexdigest()}


PATCHESSERVER_PATH = ":System Libraries:PatchesServer"
PATCHESSERVER_SHA256 = "344b6a79e388a079b634aa75ec07885ca1778c9289bc065ff3a46fd841a56348"   # D11E4 original
PATCHESSERVER_BLOCK = 0xCE0        # InternalInstallPatch, the trap-address special case, 14 words
PATCHESSERVER_OLD = ("80a10054 80c1008c 90a60004 80e1008c 81070000 81210050 91090034 "
                     "81410054 81610050 914b0038 81810054 806c0000 38800000 90830004")
PATCHESSERVER_NEW = ("80a10054 80c1008c 90a60004 81060000 81210050 91090034 90a90038 "
                     "80650000 38800000 2c030000 41820008 90830004 60000000 60000000")


def install_patchesserver_nil_guard(img: bytearray) -> dict:
    """D4 (2026-12-03): PatchesServer InternalInstallPatch, for a trap-address patch, clears the back link
    of the new entry's successor (entry->next->prev = 0) without checking that there is one. The new entry
    is usually last, so the store went to $0004 (392 times in one MacDraw run). The routine's reloads of the
    same stack slots leave room to rewrite the 14 words in place: the same three stores, then the clear only
    when entry->next is not NIL (as InsertEntryIntoPatchChain already does)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, PATCHESSERVER_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    if hashlib.sha256(old).hexdigest() != PATCHESSERVER_SHA256:
        raise ValueError("PatchesServer is not the known D11E4 original; refusing the NIL-store guard")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    at = code_off + PATCHESSERVER_BLOCK
    want, repl = bytes.fromhex(PATCHESSERVER_OLD.replace(" ", "")), bytes.fromhex(PATCHESSERVER_NEW.replace(" ", ""))
    if old[at : at + len(want)] != want:
        raise ValueError("unexpected InternalInstallPatch code")
    new = old[:at] + repl + old[at + len(repl):]
    write_fork(img, vol, ent.d_exts, new + bytes(ent.d_py_len - len(new)))
    return {"id": "D4-PatchesServer-InternalInstallPatch-nil-store", "file": ent.path, "size": len(new),
            "patch": f"code+0x{PATCHESSERVER_BLOCK:x}..+0x{PATCHESSERVER_BLOCK + len(repl):x}: guard next->prev = 0",
            "sha256": hashlib.sha256(new).hexdigest()}

PATCHES_PATH = ":System Libraries:RuntimeBundle:Patches"
PATCHES_SHA256 = "f2dfd4de262c85cd8c58447052a841f3f448e1da9f8e7ab5d6bb3dbb97e28597"   # D11E4 original
PATCHES_SET_EPILOGUE = 0x13D8       # NormalizedSetTrapAddress: addi r1,r1,96 (every path ends here)
PATCHES_TOC = 0xB4                  # data-section offset of the TOC (NSetTrapAddress transition vector word 1)
PATCHES_TRAP_HOOK_DISP = 0xC70      # must equal kTrapHookTocDisp in blue_box_68k_exception_vectors.c


def _patches_trap_hook_stub(stub: int) -> bytes:
    """NormalizedSetTrapAddress epilogue: if the hook word at r2+disp is non-zero, call it (no arguments;
    the function's own 96-byte frame is still live, r3 kept at 0x58(r1)), then finish the epilogue."""
    words = [0x81820000 | PATCHES_TRAP_HOOK_DISP,             # lwz r12,disp(r2)        (hook: TVector or 0)
             0x2C0C0000, 0x41820024,                          # cmpwi r12,0; beq done (+9 words)
             0x90610058, 0x90410014,                          # stw r3,0x58(r1); stw r2,20(r1)
             0x800C0000, 0x804C0004, 0x7C0903A6, 0x4E800421,  # lwz r0,0(r12); lwz r2,4(r12); mtctr r0; bctrl
             0x80410014, 0x80610058,                          # lwz r2,20(r1); lwz r3,0x58(r1)
             0x38210060]                                      # done: addi r1,r1,96     (the replaced instruction)
    words.append(_ppc_branch(stub + 4 * len(words), PATCHES_SET_EPILOGUE + 4, False))
    return b"".join(struct.pack(">I", w) for w in words)


def patches_trap_hook_pef(old: bytes) -> tuple[bytes, int, int]:
    """HyperCard 'WILD' (D3 remainder) transform on RuntimeBundle:Patches: one zero-filled hook word in the
    data section and a NormalizedSetTrapAddress epilogue that calls through it. Returns
    (new_pef, stub_code_offset, hook_data_offset)."""
    if hashlib.sha256(old).hexdigest() != PATCHES_SHA256:
        raise ValueError("Patches is not the known D11E4 original; refusing the trap-table mirror hook")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[PATCHES_SET_EPILOGUE - 8 : PATCHES_SET_EPILOGUE + 16] != bytes.fromhex(
            "80410014480000043821006080010008" "7c0803a64e800020"):
        raise ValueError("unexpected NormalizedSetTrapAddress epilogue")
    new, slot = pef_grow_data_zero_fill(old, 4)
    if slot - PATCHES_TOC != PATCHES_TRAP_HOOK_DISP:
        raise ValueError(f"hook slot data+0x{slot:x} is not TOC+0x{PATCHES_TRAP_HOOK_DISP:x}")
    stub = len(code)
    new, at = pef_grow_code_section(new, _patches_trap_hook_stub(stub))
    if at != stub:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + PATCHES_SET_EPILOGUE, _ppc_branch(PATCHES_SET_EPILOGUE, stub, False))
    return bytes(out), stub, slot


def install_patches_trap_hook(img: bytearray) -> dict:
    """HyperCard 2.3 'WILD' crash (D3 remainder): HyperCard's PowerPC glue reads the classic trap tables at
    $0E00/$0400 directly, which D11E4 leaves as 0xFFFFFFFF (its real tables are TrapTable's
    gToolboxTrapTable/gOSTrapTable). Owner decision 2026-12-03: mirror the tables into Blue Box low memory
    and keep them in sync on SetTrapAddress, without relocating dispatch. 68kExceptionVectors makes the
    start-up copy; this hook lets it re-copy after every NormalizedSetTrapAddress, in the caller's context
    (Patches' data is per process; only the Blue Box's hook word is set)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, PATCHES_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, stub, slot = patches_trap_hook_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Patches grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D3-Patches-SetTrapAddress-mirror-hook", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "hook": f"data+0x{slot:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


INTERMEDIATE_LIBS_PATH = ":System Libraries:68kEnvironment:IntermediateLibsBundle"
INTERMEDIATE_LIBS_SHA256 = "02cf8f3b73ebcf764405ff0efc3713456a5b3eacc7dbfe7e01a7a554c57feca6"   # D11E4 original
QTDIL_OFFSET = 0x10910             # QuickTimeLibDIL container in the bundle's data fork (cfrg member)
TEDIL_OFFSET = 0x19610             # TranslationExtensionsDIL container (imports 2 symbols, all from QuickTimeLib)
QUICKTIME_IMPORTER_DILS = ((QTDIL_OFFSET, "QuickTimeLibDIL"), (TEDIL_OFFSET, "TranslationExtensionsDIL"))
PEF_WEAK_IMPORT_SYM = 0x80         # kPEFWeakImportSymMask (imported-symbol class byte)


def _weak_quicktimelib_import(old: bytes, new: bytearray, pef: int, label: str) -> int:
    """Mark the QuickTimeLib import library of the DIL container at data+pef, and each symbol it imports, weak."""
    if old[pef : pef + 12] != b"Joy!peffpwpc":
        raise ValueError(f"no PEF container at the {label} offset")
    nsec = struct.unpack(">H", old[pef + 32 : pef + 34])[0]
    loaders = [i for i in range(nsec) if old[pef + 40 + 28 * i + 24] == 4]
    if len(loaders) != 1:
        raise ValueError(f"{label}: expected one loader section")
    ld = pef + struct.unpack(">I", old[pef + 40 + 28 * loaders[0] + 20 : pef + 40 + 28 * loaders[0] + 24])[0]
    nlibs, nsyms = struct.unpack(">II", old[ld + 24 : ld + 32])
    str_off = struct.unpack(">I", old[ld + 40 : ld + 44])[0]
    changed = 0
    for k in range(nlibs):
        e = ld + 56 + 24 * k
        name_off, _, _, count, first = struct.unpack(">IIIII", old[e : e + 20])
        name = old[ld + str_off + name_off : old.index(0, ld + str_off + name_off)]
        if name != b"QuickTimeLib":
            continue
        new[e + 20] |= PEF_WEAK_IMPORT_LIB
        for j in range(first, first + count):
            new[ld + 56 + 24 * nlibs + 4 * j] |= PEF_WEAK_IMPORT_SYM
        changed = count
    if changed == 0:
        raise ValueError(f"{label} does not import QuickTimeLib")
    return changed


def qtdil_weak_import_bundle(old: bytes) -> tuple[bytes, int]:
    """QT-DIL transform on the IntermediateLibsBundle data fork: in every DIL that imports QuickTimeLib
    (QuickTimeLibDIL, TranslationExtensionsDIL) the QuickTimeLib import library and each symbol it imports
    become weak. Same length; only option/class bytes change. Returns (new bytes, weak symbol count)."""
    if hashlib.sha256(old).hexdigest() != INTERMEDIATE_LIBS_SHA256:
        raise ValueError("IntermediateLibsBundle is not the known D11E4 original; refusing the QuickTimeLib DIL fix")
    new = bytearray(old)
    total = sum(_weak_quicktimelib_import(old, new, pef, label) for pef, label in QUICKTIME_IMPORTER_DILS)
    return bytes(new), total


def install_qtdil_weak_import(img: bytearray) -> dict:
    """QuickTimeLibDIL (owner decision 2026-12-04, with the R1 library pointing traps $AAA3/$AAAA/$ABC2 at
    _Unimplemented): the DIL imports 878 QuickTimeLib symbols, 430 of which D11E4's QuickTimeLib does not
    export (e.g. GetRgnClipAtom), so it can never load; Mixed Mode then reports "failed to load DIL ... -2807"
    and the Blue Box loops on SysError -2526. Making the import library and every imported symbol weak lets
    it load; a call to a missing function finds a nil address (reachable only if a program calls those
    QuickTime routines, which 7.5.5 without QuickTime does not provide either). TranslationExtensionsDIL
    (two $ABFC selectors) imports SetTranslationAdvertisement/UpdateTranslationProgress from QuickTimeLib and
    fails the same way (GestaltProbe run 20261204_095326), so its QuickTimeLib import is made weak too."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, INTERMEDIATE_LIBS_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, count = qtdil_weak_import_bundle(old)
    write_fork(img, vol, ent.d_exts, new + bytes(ent.d_py_len - len(new)))
    return {"id": "QTDIL-weak-QuickTimeLib-import", "file": ent.path, "weak_symbols": count,
            "sha256": hashlib.sha256(new).hexdigest()}


DIALOGS_PATH = ":System Libraries:Dialogs"
DIALOGS_F06_SHA256 = "98d46e075d22ada4d7fd53254a4988f0752296a16dcf6c43d46862983efbb141"   # D11E4 + F-06
DIALOGS_TOC = 0x3F4                  # data-section offset of the TOC (GetDialogItemType transition vector word 1)
DIALOGS_KEYSEL_SITE = 0xA68          # IsKeyboardSelectableItem: lwz r3,0x38(r1) (item pointer), before the SOM query
DIALOGS_KEYSEL_EPILOGUE = 0xA94      # IsKeyboardSelectableItem: addi r1,r1,0x40 (shared epilogue)
DIALOGS_FOCUS_FLAG_DISP = 0x3000     # must equal kDialogFocusTocDisp in blue_box_68k_exception_vectors.c
DIALOG_ITEM_EDIT_TEXT = 16           # classic editText item type (itemDisable 0x80 masked off)


def _ppc_bc(here: int, target: int, bo_bi: int) -> int:
    """Conditional branch (bc, no link) from here to target; bo_bi = 0x41820000 beq, 0x40820000 bne,
    0x41810000 bgt, 0x40800000 bge."""
    disp = target - here
    if disp & 3 or not -0x8000 <= disp < 0x8000:
        raise ValueError(f"bc displacement {disp:#x} out of range")
    return bo_bi | (disp & 0xFFFC)


def _dialogs_keysel_stub(stub: int) -> bytes:
    """IsKeyboardSelectableItem tail: with the per-process flag word at r2+disp set (Blue Box only), the
    7.5.5 Dialog Manager rule decides for the classic item types -- editText (16) is keyboard-selectable;
    controls (4-7), statText (8), iconItem (32) and picItem (64) are not -- and every other type (userItem,
    and Copland's own native items such as Standard File's file list) keeps the original SOM query, so
    native code running inside a classic application (Standard File) can still focus its own items.
    24 words (16-byte multiple)."""
    w: list[int] = [0] * 24
    here = lambda i: stub + 4 * i  # noqa: E731
    ORIGINAL, NO, YES = 21, 17, 19
    w[0] = 0x81820000 | DIALOGS_FOCUS_FLAG_DISP           # lwz r12,disp(r2)          (flag: 0 = Copland rules)
    w[1] = 0x2C0C0000                                     # cmpwi r12,0
    w[2] = 0x80610038                                     # lwz r3,0x38(r1)           (the replaced instruction)
    w[3] = _ppc_bc(here(3), here(ORIGINAL), 0x41820000)   # beq original
    w[4] = 0xA983000C                                     # lha r12,0xC(r3)           (GetItemType: item+0xC)
    w[5] = 0x558C067E                                     # clrlwi r12,r12,25         (& 0x7F: itemDisable off)
    w[6] = 0x2C0C0000 | DIALOG_ITEM_EDIT_TEXT             # cmpwi r12,16
    w[7] = _ppc_bc(here(7), here(YES), 0x41820000)        # beq yes
    w[8] = 0x280C0008                                     # cmplwi r12,8
    w[9] = _ppc_bc(here(9), here(13), 0x41810000)         # bgt high
    w[10] = 0x280C0004                                    # cmplwi r12,4
    w[11] = _ppc_bc(here(11), here(NO), 0x40800000)       # bge no                    (4..8: controls, statText)
    w[12] = _ppc_branch(here(12), here(ORIGINAL), False)  # b original                (0..3: userItem, ...)
    w[13] = 0x2C0C0020                                    # high: cmpwi r12,32        (iconItem)
    w[14] = _ppc_bc(here(14), here(NO), 0x41820000)       # beq no
    w[15] = 0x2C0C0040                                    # cmpwi r12,64              (picItem)
    w[16] = _ppc_bc(here(16), here(ORIGINAL), 0x40820000) # bne original
    w[17] = 0x38600000                                    # no: li r3,0
    w[18] = _ppc_branch(here(18), DIALOGS_KEYSEL_EPILOGUE, False)
    w[19] = 0x38600001                                    # yes: li r3,1
    w[20] = _ppc_branch(here(20), DIALOGS_KEYSEL_EPILOGUE, False)
    w[21] = _ppc_branch(here(21), DIALOGS_KEYSEL_SITE + 4, False)   # original: continue (r3 = item)
    w[22] = w[23] = 0x60000000                            # nop nop
    return b"".join(struct.pack(">I", x) for x in w)


def dialogs_classic_focus_pef(old: bytes) -> tuple[bytes, int, int]:
    """Dialog-focus transform on the Dialogs fragment: one zero-filled flag word in the (per-process) data
    section and a branch at IsKeyboardSelectableItem+0x74 to the stub above.
    Returns (new_pef, stub_code_offset, flag_data_offset)."""
    if hashlib.sha256(old).hexdigest() != DIALOGS_F06_SHA256:
        raise ValueError("Dialogs is not the known D11E4 + F-06 fragment; refusing the classic dialog-focus fix")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[DIALOGS_KEYSEL_SITE - 8 : DIALOGS_KEYSEL_SITE + 8] != bytes.fromhex("48007311600000008061003880830008"):
        raise ValueError("unexpected IsKeyboardSelectableItem bytes at the item-pointer reload")
    if code[DIALOGS_KEYSEL_EPILOGUE : DIALOGS_KEYSEL_EPILOGUE + 4] != bytes.fromhex("38210040"):
        raise ValueError("unexpected IsKeyboardSelectableItem epilogue")
    if _fragment_toc(old) != DIALOGS_TOC:
        raise ValueError("unexpected Dialogs TOC")
    new, slot = pef_grow_data_zero_fill(old, 4)
    if slot - DIALOGS_TOC != DIALOGS_FOCUS_FLAG_DISP:
        raise ValueError(f"flag slot data+0x{slot:x} is not TOC+0x{DIALOGS_FOCUS_FLAG_DISP:x}")
    stub = len(code)
    new, at = pef_grow_code_section(new, _dialogs_keysel_stub(stub))
    if at != stub:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + DIALOGS_KEYSEL_SITE, _ppc_branch(DIALOGS_KEYSEL_SITE, stub, False))
    return bytes(out), stub, slot


DIALOGS_SETFOCUS_SKIP = 0x2DC        # _eSetDialogKeyboardFocusItem: beq past Unset/Set when the item is unchanged


def dialogs_focus_refresh_pef(pef: bytes) -> bytes:
    """Type-select fix (owner adoption 2026-12-06, after scratch prototype s38ts): the public
    SetDialogKeyboardFocusItem (code +0x28C) skips its UnsetDialogItemKeyboardFocus/SetDialogItemKeyboardFocus
    pair when the item already holds the dialog's recorded focus (realDialog+62). Dialogs' own BeginInDialog
    records the first keyboard-selectable item as focused before Navigation's Open dialog has activated its
    file-list panel, so the panel is never told; Navigation's later SetFocus is then skipped, the list has no
    focus and typed keys never reach its type-select. Always doing the Unset/Set notifies the panel.
    BeginInDialog calls the internal routine and is unaffected. Runtime trace and disassembly:
    documentation/archive/testing/B2S_Standardized_Stress_Failure_Ledger_to_2026-12-17.md (Open dialog type-select)."""
    code_off = struct.unpack(">I", pef[40 + 20 : 40 + 24])[0]
    at = code_off + DIALOGS_SETFOCUS_SKIP
    if pef[at - 4 : at + 8] != bytes.fromhex("7C0940004182002880610038"):
        raise ValueError("unexpected SetDialogKeyboardFocusItem bytes at the unchanged-item test")
    out = bytearray(pef)
    struct.pack_into(">I", out, at, 0x60000000)   # nop
    return bytes(out)


def install_dialogs_classic_focus(img: bytearray) -> dict:
    """Classic dialog focus (owner decision 2026-12-04, "7.5.5 rules for classic apps"): Copland's
    IsKeyboardSelectableItem asks each item's SOM object, so buttons and other controls take the keyboard
    focus. In a classic dialog the first keyboard-selectable item then gets the focus instead of the first
    editText item (no initial caret; MacDraw Pro's registration dialog), and Tab or typed keys move the
    button focus. On 7.5.5 only editText items take the focus. Dialogs' data is per process and all classic
    applications run in the Blue Box process, so 68kExceptionVectors sets the flag there; native
    applications keep a zero flag and Copland's behaviour."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, DIALOGS_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, stub, slot = dialogs_classic_focus_pef(old)
    new = dialogs_focus_refresh_pef(new)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Dialogs grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "Dialogs-classic-keyboard-focus", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "flag": f"data+0x{slot:x}",
            "focus_refresh": f"code+0x{DIALOGS_SETFOCUS_SKIP:x} beq -> nop",
            "sha256": hashlib.sha256(new).hexdigest()}


GESTALT_PATH = ":System Libraries:Gestalt"
GESTALT_SHA256 = "87abae5fda5b42b6ac3aa2fd71cf9a3debad4d1b8d8973cf43e5b47cc74eff64"   # D11E4 original
GESTALT_TOC = 0xC0                    # data-section offset of the TOC
GESTALT_INSTALL_ORPHANS = 0x1CD8      # InstallOrphanSelectors entry (mflr r0)
GESTALT_ORPHAN_TABLE_DISP = -0x1C     # lwz r3,-0x1C(r2): TOC slot holding the orphan table's address
GESTALT_HARDWARE_LIB = "GestaltHardware"
GESTALT_HARDWARE_SYM = "GestaltHardware_OrphanTable"


def _gestalt_orphan_stub(stub: int, import_disp: int) -> bytes:
    """InstallOrphanSelectors prologue: if the weak import is bound, call
    GestaltHardware_OrphanTable(table) and, if it returns a table, store it in the TOC slot the walk
    reads; then run the original entry. 24 words."""
    tbl = GESTALT_ORPHAN_TABLE_DISP & 0xFFFF
    words = [0x7C0802A6, 0x90010008, 0x9421FFC0,              # mflr r0; stw r0,8(r1); stwu r1,-64(r1)
             0x81820000 | (import_disp & 0xFFFF),             # lwz r12,disp(r2)        (TVector or nil: weak)
             0x2C0C0000, 0x4182002C,                          # cmpwi r12,0; beq done
             0x90410014, 0x80620000 | tbl,                    # stw r2,20(r1); lwz r3,-0x1C(r2) (D11E4 table)
             0x800C0000, 0x804C0004, 0x7C0903A6, 0x4E800421,  # lwz r0,0(r12); lwz r2,4(r12); mtctr r0; bctrl
             0x80410014,                                      # lwz r2,20(r1)
             0x2C030000, 0x41820008,                          # cmpwi r3,0; beq done
             0x90620000 | tbl,                                # stw r3,-0x1C(r2)        (table for this walk)
             0x38210040, 0x80010008, 0x7C0803A6,              # done: addi r1,r1,64; lwz r0,8(r1); mtlr r0
             0x7C0802A6]                                      # mflr r0                 (the replaced instruction)
    words.append(_ppc_branch(stub + 4 * len(words), GESTALT_INSTALL_ORPHANS + 4, False))
    words += [0x60000000] * (-len(words) % 4)                 # keep the code section 16-byte aligned
    return b"".join(struct.pack(">I", w) for w in words)


def gestalt_hardware_hook_pef(old: bytes) -> tuple[bytes, int, int]:
    """Gestalt transform: weak import of GestaltHardware_OrphanTable and the InstallOrphanSelectors
    entry stub. Returns (new_pef, stub_code_offset, import_slot_data_offset)."""
    if hashlib.sha256(old).hexdigest() != GESTALT_SHA256:
        raise ValueError("Gestalt is not the known D11E4 original; refusing the hardware-selector hook")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[GESTALT_INSTALL_ORPHANS : GESTALT_INSTALL_ORPHANS + 16] != bytes.fromhex("7c0802a6900100089421ff708062ffe4"):
        raise ValueError("unexpected InstallOrphanSelectors prologue")
    if _fragment_toc(old) != GESTALT_TOC:
        raise ValueError("unexpected Gestalt TOC")
    new, slot, _ = pef_append_import(pef_loader_last(old), GESTALT_HARDWARE_LIB, GESTALT_HARDWARE_SYM, weak=True)
    disp = slot - GESTALT_TOC
    if not -0x8000 <= disp < 0x8000:
        raise ValueError("import slot out of TOC range")
    stub = len(code)
    new, at = pef_grow_code_section(new, _gestalt_orphan_stub(stub, disp))
    if at != stub:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + GESTALT_INSTALL_ORPHANS, _ppc_branch(GESTALT_INSTALL_ORPHANS, stub, False))
    return bytes(out), stub, slot


def install_gestalt_hardware_hook(img: bytearray) -> dict:
    """D12 (owner decision 2026-12-03/04): Gestalt's boot-time orphan table hard-codes the machine
    identity ('mach' 112, 'cput' 601, 'rom ' 4 MB, 'hdwr' 0x80000, 'micn' 0). Gestalt gets a weak import of
    the project library GestaltHardware (source/copland/system/gestalt_hardware.c), which returns the
    table with those values derived from the running hardware; native and classic processes see them
    from boot. Without the library the import stays nil and Gestalt behaves as before."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, GESTALT_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, stub, slot = gestalt_hardware_hook_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Gestalt grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D12-Gestalt-hardware-orphan-selectors", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "stub": f"code+0x{stub:x}", "import_slot": f"data+0x{slot:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


BLOCK_STORAGE_SERVER_PATH = ":Hardware Support:BlockStorageServer"
BLOCK_STORAGE_SERVER_D11E4_SHA256 = "2fceaa2201d1f366c66fe924fca52f52f5cf6ce2404e774463919d931dc46248"   # D11E4 original
CANONICAL_BSS_PEF = REPO_ROOT / "config/pef/canonical/BlockStorageServer.pef"
CANONICAL_BSS_SHA256 = "2bf030fcae391d79f3c2cb5e0122d06d383718c110e5946ff96e768d885e0018"   # tracked build input


def block_storage_server_replacement(old: bytes, new: bytes) -> bytes:
    """G3 (owner decisions 2026-12-06): BlockStorageServer is replaced by the project's D11E4-matching
    rebuild (source/copland/drivers/block_storage_server_d11e4.c; notes in
    documentation/research/findings/BlockStorageServer_D11E4_Rebuild.md). Only D11E4's own server is
    replaced, and only by a PowerPC PEF container. Its 'cfrg' gives length 0 (the whole data fork), so a
    shorter fragment loads unchanged."""
    if hashlib.sha256(old).hexdigest() != BLOCK_STORAGE_SERVER_D11E4_SHA256:
        raise ValueError("BlockStorageServer is not the D11E4 original; refusing to replace it")
    if new[:12] != b"Joy!peffpwpc":
        raise ValueError("replacement BlockStorageServer is not a PowerPC PEF container")
    return new


def install_block_storage_server(img: bytearray, new_pef: bytes) -> dict:
    """Write the rebuilt BlockStorageServer over D11E4's in its existing allocation (zero-padded) and set
    the catalog's logical data-fork length. The resource fork is not touched."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, BLOCK_STORAGE_SERVER_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = block_storage_server_replacement(old, new_pef)
    if len(new) > ent.d_py_len:
        raise ValueError(f"BlockStorageServer rebuild is {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "G3-BlockStorageServer-D11E4-rebuild", "file": ent.path, "old_size": len(old),
            "new_size": len(new), "sha256": hashlib.sha256(new).hexdigest()}


QUICKDRAW_PATH = ":System Libraries:Quickdraw"
# D11E4 QuickDraw after the B2-S patches F-01 and F-24q (apply_b2s_patches), which this transform follows
QUICKDRAW_B2S_SHA256 = "8d72342923a6d843adba2fa6b3552f1b9b0a65883907a1f15cce517b3ce739a3"
QUICKDRAW_TOC = 0xAD4
# _eGetQDGlobals (code +0xAB14): li r3,13; GetEmulatorRegister; lwz r4,0(r3); return r4 - 0xCA. Every reader of
# the QuickDraw globals goes through it (QuickDraw itself and its importers Windows, Palettes, QDOffscreen and
# TextObjectsBundle).
QUICKDRAW_GQG_SITE = 0xAB30        # lwz r4,0(r3)   (r3 = the 68K A5)
QUICKDRAW_GQG_EPILOGUE = 0xAB48    # addi r1,r1,0x40; lwz r0,8(r1); mtlr r0; blr   (result in r3)
QUICKDRAW_GQG_BYTES = bytes.fromhex(
    "38600 00d 5463043e 4805d929 80410014 80830000 90810038 80610038 38a000ca 38a50000 7c651810"
    " 38210040 800100087c0803a64e800020".replace(" ", ""))   # code +0xAB20 .. +0xAB58
# The private QuickDraw globals returned when the A5 world is unusable: globals (206 B, padded to 208), an empty
# GrafPort (108 B), an empty region (10 B, padded to 12) and the region's master pointer.
QD_PRIVATE_PORT, QD_PRIVATE_RGN, QD_PRIVATE_MASTER, QD_PRIVATE_SIZE = 208, 316, 328, 332
# D11E4's arrow cursor: data, mask, hotSpot (1,1) -- the 68 bytes ResetCursorToArrow copies (QuickDraw data +0x4FD0)
QD_ARROW_CURSOR = (0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00, 0x7F80, 0x7C00, 0x6C00,
                   0x4600, 0x0600, 0x0300, 0x0300, 0x0000,
                   0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00, 0xFF00, 0xFF80, 0xFFC0, 0xFFE0, 0xFE00,
                   0xEF00, 0xCF00, 0x8780, 0x0780, 0x0380, 0x0001, 0x0001)


def _quickdraw_gqg_guard(base: int, cache_disp: int, block_disp: int, space_disp: int, area_disp: int) -> bytes:
    """Code that _eGetQDGlobals branches to at QUICKDRAW_GQG_SITE, in its 64-byte frame, with r3 = A5 and
    r2 = QuickDraw's TOC; it leaves with r3 = the QuickDraw globals base through the routine's epilogue.

    Usable A5 world: A5 even, A5..A5+3 mapped, p = *(A5) even and the globals p-0xCA..p+3 mapped (Kernel
    CurrentAddressSpaceID + GetAreaFromAddress) -> p - 0xCA, as before. The last good (A5, p) pair is cached at
    TOC+cache_disp, so the usual case costs ten instructions. Unusable -> the private globals at TOC+block_disp,
    initialized once (D11E4 arrow, randSeed 1, thePort = an empty GrafPort whose visRgn and clipRgn are an empty
    region). Uses r0, r3-r6, r12, ctr, cr0 and the frame's words at 56 and 60."""
    w: list = []
    labels: dict[str, int] = {}

    def at(name: str) -> None:
        labels[name] = 4 * len(w)

    def d16(x: int) -> int:
        if not -0x8000 <= x < 0x8000:
            raise ValueError(f"displacement {x:#x} out of range")
        return x & 0xFFFF

    ca5, cp, blk = d16(cache_disp), d16(cache_disp + 4), d16(block_disp)
    w += [0x70600001, ("bne", "fallback"),                    # andi. r0,r3,1  (odd A5)
          0x80A20000 | ca5, 0x7C032840, ("bne", "slow"),      # lwz r5,cacheA5(r2); cmplw r3,r5
          0x80830000, 0x80A20000 | cp, 0x7C042840, ("bne", "slow"),   # lwz r4,0(r3); lwz r5,cacheP(r2); cmplw
          0x3864FF36, ("b", "epilogue")]                      # addi r3,r4,-0xCA
    at("slow")
    w += [0x90610038, 0x7C641B78, ("bl", "mapped"), ("bne", "fallback"),        # stw r3,56(r1); mr r4,r3
          0x80810038, 0x38840003, ("bl", "mapped"), ("bne", "fallback"),        # A5 + 3
          0x80610038, 0x80830000, 0x70800001, ("bne", "fallback"),              # p = *(A5); odd p
          0x9081003C, 0x3884FF36, ("bl", "mapped"), ("bne", "fallback"),        # stw r4,60(r1); p - 0xCA
          0x8081003C, 0x38840003, ("bl", "mapped"), ("bne", "fallback"),        # p + 3
          0x80610038, 0x90620000 | ca5, 0x8081003C, 0x90820000 | cp,            # cache (A5, p)
          0x3864FF36, ("b", "epilogue")]
    at("fallback")
    w += [0x38C20000 | blk,                                   # addi r6,r2,block
          0x80060000 | QD_PRIVATE_MASTER, 0x2C000000, ("bne", "done"),   # master pointer set = initialized
          0x38000001, 0x9006004C]                             # randSeed (+0x4C) = 1
    for k, v in enumerate(QD_ARROW_CURSOR):                   # arrow (+0x5E)
        w += [0x38000000 | v, 0xB0060000 | (0x5E + 2 * k)]    # li r0,v; sth r0,off(r6)
    w += [0x38000000 | 10, 0xB0060000 | QD_PRIVATE_RGN,       # region rgnSize = 10, rgnBBox empty
          0x38A60000 | QD_PRIVATE_RGN,                        # addi r5,r6,region
          0x38060000 | QD_PRIVATE_MASTER,                     # addi r0,r6,master
          0x90060000 | QD_PRIVATE_PORT + 24, 0x90060000 | QD_PRIVATE_PORT + 28,   # visRgn, clipRgn = &master
          0x38060000 | QD_PRIVATE_PORT,                       # addi r0,r6,port
          0xB00600CC, 0x5400843E, 0xB00600CA,                 # thePort (+0xCA, 2-byte aligned) = &port
          0x90A60000 | QD_PRIVATE_MASTER]                     # stw r5,master(r6): master = &region (last)
    at("done")
    w += [0x7CC33378, ("b", "epilogue")]                      # mr r3,r6
    at("mapped")                                              # cr0 eq <=> the address in r4 is mapped
    w += [0x7C0802A6, 0x90010008, 0x9421FFB0, 0x9081003C,     # mflr r0; stw r0,8(r1); stwu r1,-0x50(r1); stw r4
          ("bl", "space_glue"), 0x80410014,
          0x8081003C, 0x38A10040,                             # lwz r4,0x3c(r1); addi r5,r1,0x40 (&area)
          ("bl", "area_glue"), 0x80410014,
          0x2C030000,                                         # cmpwi r3,0   noErr: mapped
          0x38210050, 0x80010008, 0x7C0803A6, 0x4E800020]
    for name, disp in (("space_glue", space_disp), ("area_glue", area_disp)):
        at(name)
        w += [0x81820000 | d16(disp), 0x90410014, 0x800C0000, 0x804C0004, 0x7C0903A6, 0x4E800420]
    out = []
    for i, x in enumerate(w):
        here = base + 4 * i
        if isinstance(x, tuple):
            kind, name = x
            to = QUICKDRAW_GQG_EPILOGUE if name == "epilogue" else base + labels[name]
            x = _ppc_bc(here, to, 0x40820000) if kind == "bne" else _ppc_branch(here, to, kind == "bl")
        out.append(struct.pack(">I", x))
    return b"".join(out)


def quickdraw_gqg_guard_pef(old: bytes) -> tuple[bytes, int, int, int]:
    """FBB-6 transform on the (B2-S patched) QuickDraw fragment.
    Returns (new_pef, guard_code_offset, cache_data_offset, private_globals_data_offset)."""
    if hashlib.sha256(old).hexdigest() != QUICKDRAW_B2S_SHA256:
        raise ValueError("QuickDraw is not the known D11E4 + F-01 + F-24q build; refusing the FBB-6 guard")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[0xAB20 : 0xAB20 + len(QUICKDRAW_GQG_BYTES)] != QUICKDRAW_GQG_BYTES:
        raise ValueError("unexpected _eGetQDGlobals bytes")
    if _fragment_toc(old) != QUICKDRAW_TOC:
        raise ValueError("unexpected QuickDraw TOC")
    new, space_slot, _ = pef_append_import(pef_loader_last(old), "Kernel", "CurrentAddressSpaceID")
    new, area_slot, _ = pef_append_import(new, "Kernel", "GetAreaFromAddress")
    new, cache = pef_grow_data_zero_fill(new, 8 + QD_PRIVATE_SIZE)
    block = cache + 8
    guard = len(code)
    body = _quickdraw_gqg_guard(guard, cache - QUICKDRAW_TOC, block - QUICKDRAW_TOC,
                                space_slot - QUICKDRAW_TOC, area_slot - QUICKDRAW_TOC)
    new, at = pef_grow_code_section(new, body)
    if at != guard:
        raise AssertionError("code growth offset mismatch")
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + QUICKDRAW_GQG_SITE, _ppc_branch(QUICKDRAW_GQG_SITE, guard, False))
    return bytes(out), guard, cache, block


def install_quickdraw_gqg_guard(img: bytearray) -> dict:
    """FBB-6 (owner 2026-12-05: "Guard _eGetQDGlobals"; replaces backstop E and R1's A5 repair).
    When a classic application dies through the 68K exception exit, its 68K A5 can be left pointing one byte
    past CurrentA5 (TattleTech quit after a bus error), and the CFM termination routines that run during
    ExitTask (TERM_Windows' layer disposal -> LocalToGlobal; TERM_Quickdraw -> InitCursor -> SetCursor) read the
    QuickDraw globals through it and fault, taking the Finder down with them. R1 cannot repair A5 there: inside
    its exception exit, MixedMode's current emulator context is not the application's (GetEmulatorRegister(13)
    reads 0x01DFBFE0). Every reader of the QuickDraw globals goes through _eGetQDGlobals, which now returns
    private, valid globals when the A5 world is unusable. Must run after apply_b2s_patches (F-01, F-24q)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, QUICKDRAW_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, guard, cache, block = quickdraw_gqg_guard_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"QuickDraw grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "FBB-6-QuickDraw-GetQDGlobals-unusable-A5-world-guard", "file": ent.path,
            "old_size": len(old), "new_size": len(new), "guard": f"code+0x{guard:x}",
            "cache": f"data+0x{cache:x}", "private_globals": f"data+0x{block:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


# ---------------------------------------------------------------------------------------------------------
# D8 (completion): Navigation's start folder. Every Navigation dialog -- the classic Standard File calls
# (_eSFGetFile ... _eCustomPutFile) and Navigation's own -- starts where NavigationPanel__Start puts it:
# MetaNavigationPanel::GetDefaultLocation, whose D11E4 implementation always returns the Desktop
# (SetDefaultLocation is an empty stub; NavDialog::SaveDefaultFolder already writes the chosen folder back to
# SFSaveDisk/CurDirStore, as 7.5.5 does). So the D8 globals that R1 sets at each launch were never read for
# the start folder. The implementation now returns the folder named by SFSaveDisk/CurDirStore (validated with
# FSMakeFSSpec, which also gives its canonical spec) and the Desktop when they are unset or invalid.
NAVIGATION_PATH = ":System Libraries:Navigation"
NAVIGATION_SHA256 = "bc8850aa0b8c2751010081c2285dab86073c6c41969266419730f30a11104721"   # D11E4 original
NAV_GETDEFLOC = 0x41A44                 # MacOS_Navigation_MetaNavigationPanelGetDefaultLocation (code offset)
NAV_GETDEFLOC_BYTES = bytes.fromhex(    # its prologue, up to the SOM trace test
    "7c0802a693e1fffc900100089421ffa0906100789081007c90a100808062f8f0")
NAV_DESKTOP_CTOR = 0x196C               # __ct__15DesktopIconInfoFv
NAV_DESKTOP_MAKEDESC = 0x2124           # MakeAEDesc__15DesktopIconInfoCFR6AEDescUcUc
NAV_GLUE = {"LMGetSFSaveDisk": 0x5F364, "LMGetCurDirStore": 0x5F6DC, "FSMakeFSSpec": 0x60954,
            "AECreateDesc": 0x5F484}
NAV_GLUE_BYTES = {"LMGetSFSaveDisk": "8182fae8", "LMGetCurDirStore": "8182fad4", "FSMakeFSSpec": "8182fa70",
                  "AECreateDesc": "8182f934"}      # first word of each glue (its TOC slot load)


def _navigation_default_location(base: int) -> bytes:
    """Replacement body for GetDefaultLocation(self, env, AEDesc *result), placed at code offset `base`.
    vRefNum = -SFSaveDisk, dirID = CurDirStore; both non-zero and FSMakeFSSpec(vRefNum, dirID, "") == noErr ->
    *result = AECreateDesc('fss ', spec, 70); otherwise (or if AECreateDesc fails) the original Desktop
    descriptor. Frame 160 bytes: spec at 56..125, vRefNum at 136, empty name at 140; r31 = result."""
    w: list = []
    labels: dict[str, int] = {}

    def at(name: str) -> None:
        labels[name] = 4 * len(w)

    w += [0x7C0802A6, 0x93E1FFFC, 0x90010008, 0x9421FF60,     # mflr r0; stw r31,-4(r1); stw r0,8(r1); stwu -160
          0x7CBF2B78,                                         # mr r31,r5 (result)
          ("bl", NAV_GLUE["LMGetSFSaveDisk"]), 0x80410014,
          0x7C630734, 0x7C6300D0, 0xB0610088,                 # extsh r3,r3; neg r3,r3; sth r3,136(r1)
          ("bl", NAV_GLUE["LMGetCurDirStore"]), 0x80410014,
          0x7C641B79, ("beq", "desktop"),                     # mr. r4,r3 (dirID); 0 -> Desktop
          0xA8610088, 0x2C030000, ("bge", "desktop"),         # lha r3,136(r1); vRefNum must be negative
          0x38000000, 0x9801008C, 0x38A1008C, 0x38C10038,     # li r0,0; stb r0,140(r1); r5 = ""; r6 = &spec
          ("bl", NAV_GLUE["FSMakeFSSpec"]), 0x80410014,
          0x2C030000, ("bne", "desktop"),
          0x3C606673, 0x60637320, 0x38810038, 0x38A00046, 0x7FE6FB78,   # 'fss ', &spec, 70, result
          ("bl", NAV_GLUE["AECreateDesc"]), 0x80410014,
          0x2C030000, ("beq", "done")]
    at("desktop")
    w += [0x38610038, ("bl", NAV_DESKTOP_CTOR), 0x60000000,   # DesktopIconInfo on the stack (as the original)
          0x38610038, 0x7FE4FB78, 0x38A00000, 0x38C00000,     # MakeAEDesc(obj, result, 0, 0)
          ("bl", NAV_DESKTOP_MAKEDESC), 0x60000000]
    at("done")
    w += [0x382100A0, 0x80010008, 0x7C0803A6, 0x83E1FFFC, 0x4E800020]   # addi r1,r1,160; lwz r0; mtlr; lwz r31; blr
    cond = {"beq": 0x41820000, "bne": 0x40820000, "bge": 0x40800000}
    out = []
    for i, x in enumerate(w):
        here = base + 4 * i
        if isinstance(x, tuple):
            kind, to = x
            if isinstance(to, str):
                to = base + labels[to]
            x = _ppc_bc(here, to, cond[kind]) if kind in cond else _ppc_branch(here, to, True)
        out.append(struct.pack(">I", x))
    return b"".join(out)


def navigation_default_location_pef(old: bytes) -> tuple[bytes, int]:
    """The D8 Navigation transform on the fragment bytes. Returns (new_pef, new_body_code_offset)."""
    if hashlib.sha256(old).hexdigest() != NAVIGATION_SHA256:
        raise ValueError("Navigation is not the known D11E4 original; refusing the D8 start-folder patch")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[NAV_GETDEFLOC : NAV_GETDEFLOC + len(NAV_GETDEFLOC_BYTES)] != NAV_GETDEFLOC_BYTES:
        raise ValueError("unexpected GetDefaultLocation bytes")
    for name, first in NAV_GLUE_BYTES.items():
        if code[NAV_GLUE[name] : NAV_GLUE[name] + 4] != bytes.fromhex(first):
            raise ValueError(f"unexpected {name} glue")
    body = _navigation_default_location(len(code))
    new, at = pef_grow_code_section(old, body)
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + NAV_GETDEFLOC, _ppc_branch(NAV_GETDEFLOC, at, False))
    return bytes(out), at


def install_navigation_default_location(img: bytearray) -> dict:
    """D8 completion (prototyped 2026-12-05 under delegation; adopted by the owner 2026-12-05)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, NAVIGATION_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, at = navigation_default_location_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Navigation grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "D8-Navigation-start-folder-from-SFSaveDisk-CurDirStore", "file": ent.path,
            "old_size": len(old), "new_size": len(new), "body": f"code+0x{at:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


# Save dialogs' default name (2026-12-05; adopted by the owner the same day). CustomPutFile is served by Navigation's PutFileDialog;
# its InitDialog (code +0x24014) puts the default name into the name item through the dialog's virtual text
# setter (vtable +0x3C, call at +0x24078) but never selects it, so typing goes in front of "untitled". The call
# now goes through a stub that makes it and then selects the whole name (SelectItemText(item, 0, 32767), the
# CDialog helper at +0x3BF6C), as 7.5.5's Standard File does.
NAV_D8_SHA256 = "125e11e6755ff69286ce027d3c6058500f5b2107f4cff06c4706c07dcfbcfe21"   # after the D8 patch
NAV_PUTNAME_CALL = 0x24078
NAV_PUTNAME_BYTES = bytes.fromhex("a889063c8061016881410168816a0000818b003c4803cc25")   # +0x24064..+0x2407b
NAV_SELECT_ITEM_TEXT = 0x3BF6C          # SelectItemText__7CDialogFsss
NAV_PTR_GLUE = 0x60C9C                  # pointer glue (r12 = transition vector)


def _navigation_putname_select(base: int) -> bytes:
    """Stub at code offset `base`, called in place of the name item's text-setter call with r3 = dialog,
    r4 = item, r5 = name, r12 = the setter's transition vector."""
    w = [0x90410014,                                          # stw r2,20(r1)  (the caller reloads it)
         0x7C0802A6, 0x90010008, 0x9421FFC0,                  # mflr r0; stw r0,8(r1); stwu r1,-64(r1)
         0x90610038, 0xB081003C,                              # stw r3,56(r1); sth r4,60(r1)
         ("bl", NAV_PTR_GLUE), 0x80410014,                    # the original call; lwz r2,20(r1)
         0x80610038, 0xA881003C, 0x38A00000, 0x38C07FFF,      # this, item, 0, 32767
         ("bl", NAV_SELECT_ITEM_TEXT),
         0x38210040, 0x80010008, 0x7C0803A6, 0x4E800020]
    return b"".join(struct.pack(">I", _ppc_branch(base + 4 * i, x[1], True) if isinstance(x, tuple) else x)
                    for i, x in enumerate(w))


def navigation_putname_select_pef(old: bytes) -> tuple[bytes, int]:
    """The Save-dialog default-name transform (on the original or the D8-patched Navigation).
    Returns (new_pef, stub_code_offset)."""
    if hashlib.sha256(old).hexdigest() not in (NAVIGATION_SHA256, NAV_D8_SHA256):
        raise ValueError("Navigation is not a known build; refusing the default-name patch")
    sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
    import pef_dump  # noqa: E402
    code = pef_dump.section_image(old, 0)
    if code[NAV_PUTNAME_CALL - 0x14 : NAV_PUTNAME_CALL + 4] != NAV_PUTNAME_BYTES:
        raise ValueError("unexpected PutFileDialog::InitDialog bytes")
    body = _navigation_putname_select(len(code))
    new, at = pef_grow_code_section(old, body)
    code_off = struct.unpack(">I", new[40 + 20 : 40 + 24])[0]
    out = bytearray(new)
    struct.pack_into(">I", out, code_off + NAV_PUTNAME_CALL, _ppc_branch(NAV_PUTNAME_CALL, at, True))
    return bytes(out), at


def install_navigation_putname_select(img: bytearray) -> dict:
    """Save-dialog default name selected (prototyped 2026-12-05 under delegation; adopted by the owner 2026-12-05)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, NAVIGATION_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new, at = navigation_putname_select_pef(old)
    if len(new) > ent.d_py_len:
        raise ValueError(f"Navigation grows to {len(new)} B, beyond its {ent.d_py_len} B allocation")
    write_fork(img, vol, ent.d_exts, bytes(new) + bytes(ent.d_py_len - len(new)))
    struct.pack_into(">I", ct, ent.leaf_node * 512 + ent.data_off + 26, len(new))
    write_fork(img, vol, vol.ct_exts, bytes(ct))
    return {"id": "Navigation-PutFileDialog-default-name-selected", "file": ent.path,
            "old_size": len(old), "new_size": len(new), "stub": f"code+0x{at:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


# Truncate-and-rewrite data loss (owner decision 2026-12-05: Option 3). FSCommon's cache keeps a closed file's
# buffers (ReleaseClosedForkBuffer only takes them off the fork queue), with their valid bits and their cached disk
# address (+0x58, +0x6C bit 0x40000000). TrashBlockRange (code +0x17524) returns early when the fork's buffer queue
# is empty, which it is right after an _Open, so a _SetEOF there trashes nothing; the next _Write then re-attaches the
# old buffer and writes to the file's old disk block while the catalog points at the newly allocated one. The same
# early exit skips stale buffers before uncached writes (CacheWriteForkBlksFromBuffer/CacheWriteVolBlksFromBuffer).
# The exit's branch (beq cr1 past it, +0x17600) becomes unconditional, so every block of the range is looked up in
# the hash (GetCacheHit matches by file identity and only valid blocks), as for an open fork's buffers; a found
# buffer is trashed (DoBlockRelease mode 4) and, once it has no valid block, reset (ReleaseTrashedForkBuffer).
FSCOMMON_PATH = ":System Libraries:FSCommon"
FSCOMMON_SHA256 = "d77e5afe4c7de599fc8b1d10eb76610f8b3533ab70e87bec23b9bca7bb8deeb0"   # D11E4 original
FSCOMMON_TRASH_EXIT = 0x17600                   # code offset of the queue-empty test's branch
FSCOMMON_TRASH_EXIT_OLD = 0x4186000C            # beq cr1,+0xC (queue not empty: go on to the loop)
FSCOMMON_TRASH_EXIT_NEW = 0x4800000C            # b +0xC (always go on to the loop)


def fscommon_trash_closed_buffers_pef(old: bytes) -> bytes:
    """The Option 3 transform on FSCommon's bytes (same size; one instruction)."""
    if hashlib.sha256(old).hexdigest() != FSCOMMON_SHA256:
        raise ValueError("FSCommon is not the known D11E4 original; refusing the TrashBlockRange patch")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    site = code_off + FSCOMMON_TRASH_EXIT
    if struct.unpack(">I", old[site : site + 4])[0] != FSCOMMON_TRASH_EXIT_OLD:
        raise ValueError("unexpected TrashBlockRange bytes")
    new = bytearray(old)
    struct.pack_into(">I", new, site, FSCOMMON_TRASH_EXIT_NEW)
    return bytes(new)


def install_fscommon_trash_closed_buffers(img: bytearray) -> dict:
    """Truncate-and-rewrite data loss fix (owner-chosen Option 3, 2026-12-05; see fscommon_trash_closed_buffers_pef)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, FSCOMMON_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = fscommon_trash_closed_buffers_pef(old)
    write_fork(img, vol, ent.d_exts, new + bytes(ent.d_py_len - len(new)))
    return {"id": "FSCommon-TrashBlockRange-no-empty-queue-exit", "file": ent.path, "size": len(new),
            "site": f"code+0x{FSCOMMON_TRASH_EXIT:x}", "sha256": hashlib.sha256(new).hexdigest()}


# ResEdit's missing text with the 7.5.5 "System Copy" open (owner-chosen Option 1, 2026-12-07). Opening a file
# that holds fonts registers them; for a family that already exists (Geneva, Chicago, ...) FontObjectsBundle's
# NewFontFamilySet builds a larger family record and frees the one it replaces, while every process's font
# cache still points at the freed record, so text drawing then finds no font (VERIFIED, trace run
# 20261207_024118). The fix keeps the replaced record: the free call and its TOC reload become no-ops. It leaks
# a few dozen bytes per duplicate family each time such a file is opened, until restart.
FONTOBJECTS_PATH = ":System Libraries:FontObjectsBundle"
FONTOBJECTS_SHA256 = "3695f54e541f056aa4d757276531b21a126a1c7cc6043e68b7d0fe6d7460d332"   # D11E4 original
FONTOBJECTS_FREE_SITE = 0x8B54                  # NewFontFamilySet: bl MemDbgDisposeVariable ; lwz r2,20(r1)
FONTOBJECTS_FREE_OLD = bytes.fromhex("4800589580410014")
FONTOBJECTS_FREE_NEW = bytes.fromhex("6000000060000000")   # nop ; nop


def fontobjects_keep_family_set_pef(old: bytes) -> bytes:
    """The Option 1 transform on FontObjectsBundle's bytes (same size; two instructions)."""
    if hashlib.sha256(old).hexdigest() != FONTOBJECTS_SHA256:
        raise ValueError("FontObjectsBundle is not the known D11E4 original; refusing the family-set patch")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    site = code_off + FONTOBJECTS_FREE_SITE
    if old[site : site + 8] != FONTOBJECTS_FREE_OLD:
        raise ValueError("unexpected NewFontFamilySet bytes")
    new = bytearray(old)
    new[site : site + 8] = FONTOBJECTS_FREE_NEW
    return bytes(new)


def install_fontobjects_keep_family_set(img: bytearray) -> dict:
    """Keep the replaced font family record (see fontobjects_keep_family_set_pef)."""
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, FONTOBJECTS_PATH)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = fontobjects_keep_family_set_pef(old)
    write_fork(img, vol, ent.d_exts, new + bytes(ent.d_py_len - len(new)))
    return {"id": "FontObjectsBundle-NewFontFamilySet-keep-replaced-set", "file": ent.path, "size": len(new),
            "site": f"code+0x{FONTOBJECTS_FREE_SITE:x}", "sha256": hashlib.sha256(new).hexdigest()}


# F-26 (owner option 1, 2026-12-06: from the local 7100 builder into the golden patcher at the next promotion).
# InputDevicesServer named each device's registry entry InputDev-%X from gDeviceCount, which is incremented only
# after the write lock is released; two devices added together both got InputDev-0, RegCreateEntry failed
# (-2558) and the server returned still holding the lock (no input on the 7100). The name now comes from the
# device record's own address ((rec >> 3) & 0xFFFFFF), which is unique while the device exists.
INPUTDEVICES_PATH = ":Hardware Support:InputDevicesServer"
INPUTDEVICES_SHA256 = "49c538b0183a03bdf669928c240a5b94c4f61b26e80ce767f8d1b0d505bcf562"   # D11E4 original
INPUTDEVICES_NAME_SITE = 0x6EC                  # code offset: lwz r3,-64(r2) ; lwz r5,0(r3)  (gDeviceCount)
INPUTDEVICES_NAME_OLD = bytes.fromhex("8062ffc080a30000")
INPUTDEVICES_NAME_NEW = bytes.fromhex("80a100ac54a5ea3e")   # lwz r5,172(r1) ; rlwinm r5,r5,29,8,31

# F-27 (same owner decision). Devices:Io_Common: Read/Write/Control/Status with ioRefNum 0 now return badUnitErr
# (-21), as the classic Device Manager does; D11E4's Lookup_Driver otherwise searched the unit table by
# ioNamePtr, which the Finder's Get Info "Where" Control (refNum = vcbDRefNum = 0) never sets.
DEVICES_PATH = ":System Libraries:Devices"
DEVICES_SHA256 = "226117a9a88f07989d771e95adfd87afb9fd604820f8aa2d70fbdeec16775f23"   # D11E4 original
DEVICES_REFNUM0_SITE = 0x69C4                   # code offset in Io_Common
DEVICES_REFNUM0_OLD = bytes.fromhex("8061007c80810078b064000680610078388100384bffed5d60000000b061003ca881003c2c040000")
DEVICES_REFNUM0_NEW = bytes.fromhex("b0830006a80300183860ffeb2c0000004182001080610078388100384bffed55b061003c2c030000")


def _code_site_patch_pef(old: bytes, name: str, sha256: str, site: int, old_bytes: bytes, new_bytes: bytes) -> bytes:
    """Replace old_bytes with new_bytes at code offset `site` of a pinned D11E4 PEF (same size)."""
    if hashlib.sha256(old).hexdigest() != sha256:
        raise ValueError(f"{name} is not the known D11E4 original; refusing the patch")
    at = struct.unpack(">I", old[40 + 20 : 40 + 24])[0] + site
    if old[at : at + len(old_bytes)] != old_bytes:
        raise ValueError(f"unexpected {name} bytes at code+0x{site:x}")
    new = bytearray(old)
    new[at : at + len(new_bytes)] = new_bytes
    return bytes(new)


def inputdevices_name_from_record_pef(old: bytes) -> bytes:
    """F-26 transform on InputDevicesServer's bytes (same size; two instructions)."""
    return _code_site_patch_pef(old, "InputDevicesServer", INPUTDEVICES_SHA256, INPUTDEVICES_NAME_SITE,
                                INPUTDEVICES_NAME_OLD, INPUTDEVICES_NAME_NEW)


def devices_refnum0_badunit_pef(old: bytes) -> bytes:
    """F-27 transform on Devices' bytes (same size; ten instructions reordered around the refNum-0 test)."""
    return _code_site_patch_pef(old, "Devices", DEVICES_SHA256, DEVICES_REFNUM0_SITE,
                                DEVICES_REFNUM0_OLD, DEVICES_REFNUM0_NEW)


def _install_pef_transform(img: bytearray, path: str, transform, patch_id: str, site: int) -> dict:
    vol = parse_hfs_volume(img)
    ct = bytearray(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    _, files = _parse_catalog_raw(ct)
    ent = _find_catalog_file(files, path)
    old = bytes(read_fork(img, vol, ent.d_exts, ent.d_lg_len))
    new = transform(old)
    write_fork(img, vol, ent.d_exts, new + bytes(ent.d_py_len - len(new)))
    return {"id": patch_id, "file": ent.path, "size": len(new), "site": f"code+0x{site:x}",
            "sha256": hashlib.sha256(new).hexdigest()}


def install_inputdevices_name_from_record(img: bytearray) -> dict:
    """F-26 (see inputdevices_name_from_record_pef)."""
    return _install_pef_transform(img, INPUTDEVICES_PATH, inputdevices_name_from_record_pef,
                                  "F-26-InputDevicesServer-name-from-record", INPUTDEVICES_NAME_SITE)


def install_devices_refnum0_badunit(img: bytearray) -> dict:
    """F-27 (see devices_refnum0_badunit_pef)."""
    return _install_pef_transform(img, DEVICES_PATH, devices_refnum0_badunit_pef,
                                  "F-27-Devices-IoCommon-refnum0-badUnitErr", DEVICES_REFNUM0_SITE)


# F-28 (owner Option 1, 2026-12-07; per-machine sizing decided the same evening). Before InitializeStacks,
# KernelCore's MakeStaticMapping maps every RAM page a second time and each extra mapping takes 12-byte
# PoolAllocateKernel records (up to two per page). The kernel-resident pool's only memory at that point is the
# static ggKernelResidentBigBlockSpace + ggKernelResidentPageSpace buffers in MemAllocatorGlobals (1 MB each since
# B2-S); growing past them needs the CreateArea system call, which has no kernel stack yet ("Dispatcher: No kernel
# stacks available!" above ~340 MB). The fix enlarges both buffers (section size + export offsets) and the matching
# sizes passed by MemAllocators _eMemAllocatorsInitializeEarly. The resident-pool buffers stay at 1 MB. Sizes are
# tied to the machine's physical maximum (owner): each extra MB of buffer is resident on every boot, and the Mac OS
# Loader must fit the whole section in its permanent pool (a 10 MB section stops 24 MB NuBus machines, so the 7100
# builder strips F-28). Tested sizes (MB, kernel BigBlock + kernel page), see the F-28 deep dive:
F28_LAYOUTS = {256: (1, 1), 768: (3, 2), 1024: (4, 3), 1280: (4, 4)}
F28_DEFAULT_CEILING = {"pm7500": 1024, "gossamer": 768}   # 7500/7200/8500 image; Beige G3 image
MAG_PATH = ":System Libraries:MemAllocatorGlobals"
MA_PATH = ":System Libraries:MemAllocators"
MA_EARLY_SIZE_SITES = (0x440C, 0x442C)          # _eMemAllocatorsInitializeEarly: lis r6,MB*16 / lis r10,MB*16
MA_EARLY_SIZE_OPS = (0x3CC00000, 0x3D400000)    # lis r6 / lis r10
_MAG_EXPORTS = ("ggDefaultGlobalSysAllocator", "ggKernelResidentBigBlockSpace", "ggKernelResidentPageSpace",
                "ggResidentBigBlockSpace", "ggResidentPageSpace")
_MB = 0x100000


def _mag_exports(buf: bytes | bytearray) -> dict[str, tuple[int, int]]:
    """MemAllocatorGlobals export name -> (file offset of its value, value)."""
    loader_off = struct.unpack(">I", buf[88:92])[0]
    str_off, eh_off, eh_p, exp_c = struct.unpack(">IIII", buf[loader_off + 40 : loader_off + 56])
    str_base = loader_off + str_off
    sym_base = loader_off + eh_off + (1 << eh_p) * 4 + exp_c * 4
    out = {}
    for i in range(exp_c):
        eo = sym_base + i * 10
        cls_name, val = struct.unpack(">II", buf[eo : eo + 8])
        name = bytes(buf[str_base + (cls_name & 0xFFFFFF) : str_base + (cls_name & 0xFFFFFF) + 64])
        key = next((k for k in _MAG_EXPORTS if name.startswith(k.encode())), None)
        if key is None:
            raise ValueError(f"unexpected MemAllocatorGlobals export {name[:32]!r}")
        out[key] = (eo + 4, val)
    if set(out) != set(_MAG_EXPORTS):
        raise ValueError(f"MemAllocatorGlobals exports {sorted(out)}")
    return out


def early_pool_layout(mag: bytes | bytearray) -> tuple[int, int, int, int]:
    """Current MemAllocatorGlobals buffer sizes in MB: (kernel BigBlock, kernel page, resident BigBlock, resident page)."""
    if mag[:12] != b"Joy!peffpwpc":
        raise ValueError("MemAllocatorGlobals missing Joy!peffpwpc magic")
    e = {k: v for k, (_, v) in _mag_exports(mag).items()}
    total = struct.unpack(">I", mag[48:52])[0]
    offs = [e["ggKernelResidentBigBlockSpace"], e["ggKernelResidentPageSpace"], e["ggResidentBigBlockSpace"],
            e["ggResidentPageSpace"], total]
    if e["ggDefaultGlobalSysAllocator"] != 0 or offs[0] != 8:
        raise ValueError("MemAllocatorGlobals layout not recognised")
    sizes = [offs[i + 1] - offs[i] for i in range(4)]
    if any(s <= 0 or s % _MB for s in sizes):
        raise ValueError(f"MemAllocatorGlobals buffer sizes {sizes} are not whole MB")
    return tuple(s // _MB for s in sizes)


def set_early_pool_layout(img: bytearray, krbb_mb: int, krp_mb: int) -> dict:
    """F-28: give the kernel-resident pool's two early buffers krbb_mb / krp_mb MB (works from any current layout;
    (1, 1) restores the B2-S layout). Resident-pool buffers are kept as they are."""
    if not (1 <= krbb_mb <= 15 and 1 <= krp_mb <= 15):
        raise ValueError("early pool buffer sizes must be 1..15 MB")
    vol = parse_hfs_volume(img)
    _, files = _parse_catalog_raw(read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    mag_e = _find_catalog_file(files, MAG_PATH)
    mag = read_fork(img, vol, mag_e.d_exts, mag_e.d_lg_len)
    old = early_pool_layout(mag)
    ma_e = _find_catalog_file(files, MA_PATH)
    ma = read_fork(img, vol, ma_e.d_exts, ma_e.d_lg_len)
    code = struct.unpack(">I", ma[40 + 20 : 40 + 24])[0]
    for site, op, mb in zip(MA_EARLY_SIZE_SITES, MA_EARLY_SIZE_OPS, old[:2]):
        w = struct.unpack(">I", ma[code + site : code + site + 4])[0]
        if w != op | (mb * 16):
            raise ValueError(f"MemAllocators code+0x{site:x} = {w:08x}, expected {op | (mb * 16):08x}")
    sizes = (krbb_mb, krp_mb, old[2], old[3])
    exp = _mag_exports(mag)
    off = 8
    for key, mb in zip(_MAG_EXPORTS[1:], sizes):
        struct.pack_into(">I", mag, exp[key][0], off)
        off += mb * _MB
    struct.pack_into(">I", mag, 48, off)
    for site, op, mb in zip(MA_EARLY_SIZE_SITES, MA_EARLY_SIZE_OPS, sizes[:2]):
        struct.pack_into(">I", ma, code + site, op | (mb * 16))
    write_fork(img, vol, mag_e.d_exts, mag)
    write_fork(img, vol, ma_e.d_exts, ma)
    return {"id": "F-28-early-kernel-pool", "files": [mag_e.path, ma_e.path], "layout_mb": f"{old} -> {sizes}",
            "section_total": f"{off:#x}"}


def install_early_pool_for_ceiling(img: bytearray, ram_ceiling_mb: int) -> dict:
    """F-28 for a machine whose physical RAM maximum is ram_ceiling_mb (capped at the 1280 MB static window)."""
    fits = [c for c in sorted(F28_LAYOUTS) if c >= min(ram_ceiling_mb, 1280)]
    if not fits:
        raise ValueError(f"no tested F-28 layout for {ram_ceiling_mb} MB")
    note = set_early_pool_layout(img, *F28_LAYOUTS[fits[0]])
    note["ram_ceiling_mb"] = fits[0]
    return note


# F-29 (owner 2026-12-07: raise the maximum, value left to the project). The File Manager cache (FSCommon
# InitCacheModule) is sized from physical RAM and gives every buffer header a lock; each lock is a kernel event
# group (Synchronization CreateLock -> CreateEventGroup -> CreateID). KernelCore creates the 'EVNT' ID category
# with a maximum of 32,767 entries, which is full above 512 MB (CreateLock -> -108, live read count == max).
# `li r4,32767` -> `lis r4,2` raises it to 131,072 (17 index bits; the table still grows 256 entries at a time).
KERNELCORE_PATH = ":System Libraries:KernelCore"
KERNELCORE_SHA256 = "8181a09947a4855cdd8254f39d35e576ada3b3d36e03d2222c48fca14ab80f9d"   # D11E4 original
KERNELCORE_EVNT_MAX_SITE = 0xB594               # code offset: CreateIDCategory('EVNT', max, 256) argument
KERNELCORE_EVNT_MAX_OLD = bytes.fromhex("38807fff")   # li r4,32767
KERNELCORE_EVNT_MAX_NEW = bytes.fromhex("3c800002")   # lis r4,2 (131,072)


def kernelcore_evnt_max_pef(old: bytes) -> bytes:
    """F-29 transform on KernelCore's bytes (same size; one instruction)."""
    return _code_site_patch_pef(old, "KernelCore", KERNELCORE_SHA256, KERNELCORE_EVNT_MAX_SITE,
                                KERNELCORE_EVNT_MAX_OLD, KERNELCORE_EVNT_MAX_NEW)


def install_kernelcore_evnt_max(img: bytearray) -> dict:
    """F-29 (see kernelcore_evnt_max_pef)."""
    return _install_pef_transform(img, KERNELCORE_PATH, kernelcore_evnt_max_pef,
                                  "F-29-KernelCore-EVNT-max-131072", KERNELCORE_EVNT_MAX_SITE)


# FBB-8 (owner Option A, 2026-12-07): D11E4 runs a 68K program's sound callbacks (SoundBundle
# SoundCooperativeTaskWrapper) and VBL tasks (Retrace ContextWrapper) on the Processes cooperative interrupt task
# while the program's own task is held, on the program's shared emulator context. Both wrappers saved and restored
# only D0-D3/A0-A3/A6 (GetEmulatorRegisterMultiple/SetEmulatorRegisterMultiple mask 0x4F0F), so the program
# resumed with the handler's A4/A5/A7/D4-D7/PC: Lemmings executed at 68K PC 014BBC86 (the interrupt task's Mixed
# Mode return frame) and quit with "error of type 3" (VERIFIED, runs 20261207_063744, _065820). Mask -1 saves and
# restores all 17 emulator registers. Also provisionally clears FBB-9 (TattleTech 68K exceptions at quit with a
# wrong A5; 15/15 clean runs on scratch p58).
WRAPPER_MASK_OLD = bytes.fromhex("38604f0f")    # li r3,0x4F0F
WRAPPER_MASK_NEW = bytes.fromhex("3860ffff")    # li r3,-1 (all 17 emulator registers)
SOUNDBUNDLE_PATH = ":System Libraries:SoundBundle"
SOUNDBUNDLE_SHA256 = "2b1fc13e696016349d1dfd9a7eda4fc1cb35e90db11cb295e8d566e4fdf2e321"   # D11E4 original
SOUNDBUNDLE_MASK_SITES = (0xE9CC, 0xE9EC)       # SoundCooperativeTaskWrapper: Get ... Set
RETRACE_PATH = ":System Libraries:Retrace"
RETRACE_SHA256 = "40553330409a5abf527fd30fab27eddbe680a37f280d6c5419c24a07bd4e7e37"   # D11E4 original
RETRACE_MASK_SITES = (0xC0C, 0xC3C)             # ContextWrapper: Get ... Set


def _wrapper_full_context_pef(old: bytes, name: str, sha256: str, sites: tuple[int, ...]) -> bytes:
    """FBB-8 transform: every listed `li r3,0x4F0F` becomes `li r3,-1` (same size)."""
    if hashlib.sha256(old).hexdigest() != sha256:
        raise ValueError(f"{name} is not the known D11E4 original; refusing the FBB-8 patch")
    code_off = struct.unpack(">I", old[40 + 20 : 40 + 24])[0]
    new = bytearray(old)
    for site in sites:
        at = code_off + site
        if old[at : at + 4] != WRAPPER_MASK_OLD:
            raise ValueError(f"unexpected {name} bytes at code+0x{site:x}")
        new[at : at + 4] = WRAPPER_MASK_NEW
    return bytes(new)


def soundbundle_full_context_pef(old: bytes) -> bytes:
    return _wrapper_full_context_pef(old, "SoundBundle", SOUNDBUNDLE_SHA256, SOUNDBUNDLE_MASK_SITES)


def retrace_full_context_pef(old: bytes) -> bytes:
    return _wrapper_full_context_pef(old, "Retrace", RETRACE_SHA256, RETRACE_MASK_SITES)


def install_interrupt_wrappers_full_context(img: bytearray) -> list[dict]:
    """FBB-8 (see the comment above SOUNDBUNDLE_PATH)."""
    return [_install_pef_transform(img, SOUNDBUNDLE_PATH, soundbundle_full_context_pef,
                                   "FBB-8-SoundCooperativeTaskWrapper-full-context", SOUNDBUNDLE_MASK_SITES[0]),
            _install_pef_transform(img, RETRACE_PATH, retrace_full_context_pef,
                                   "FBB-8-Retrace-ContextWrapper-full-context", RETRACE_MASK_SITES[0])]


def _refuse_quicktime_vectors(vectors_pef: Path) -> None:
    """Refuse the current 68kExceptionVectors (item L14): it leaves the QuickTime traps to the OS, so it needs
    the complete QuickTimeLib in the image, which only goldenpatch installs. Compared without the PEF's
    container time stamp (bytes 16..19), the one field in which rebuilds of the same code differ."""
    def unstamped(data: bytes) -> bytes:
        return data[:16] + data[20:]

    if unstamped(vectors_pef.read_bytes()) == unstamped(CANONICAL_68K_VECTORS_PEF.read_bytes()):
        raise ValueError(
            f"{vectors_pef}: this 68kExceptionVectors leaves the QuickTime traps alone and needs D11E4's complete "
            "QuickTimeLib in the image, which this tool does not install. Build the image with goldenpatch "
            "(tools/host/goldenpatch, --quicktime-library)."
        )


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
    gestalt_hardware_pef: Path | None = None,
    block_storage_server_pef: Path | None = None,
    keepsake: bool = True,
    ram_ceiling_mb: int | None = None,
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

    if blue_box_vectors_pef is not None:
        _refuse_quicktime_vectors(blue_box_vectors_pef)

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

    # G3 identity option B (owner 2026-12-08): the Beige G3 keeps its own root "compatible"
    gossamer_identity = None
    if gossamer:
        gossamer_identity = install_psmotherboard_gossamer_compatible(img)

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
        compat_notes.append(install_files_zero_write(img))
        compat_notes.append(install_hfsfs_mapped_append(img))
        compat_notes.append(install_processes_exit_hook(img))
        compat_notes.append(install_resources_term_close(img))
        compat_notes.append(install_resources_shadow_map(img))
        compat_notes.append(install_windows_dead_stack_windows(img))
        compat_notes.append(install_aelib_coercion_fix(img))
        compat_notes.append(install_mixedmode_zero_fill(img))
        compat_notes.append(install_textcommon_nil_out_guard(img))
        compat_notes.append(install_menus_nil_out_guard(img))
        compat_notes.append(install_menus_mdef0_menuproc(img))
        compat_notes.append(install_memory_handle_check(img))
        compat_notes.append(install_patchesserver_nil_guard(img))
        compat_notes.append(install_patches_trap_hook(img))
        compat_notes.append(install_qtdil_weak_import(img))
        compat_notes.append(install_dialogs_classic_focus(img))
        compat_notes.append(install_quickdraw_gqg_guard(img))
        compat_notes.append(install_navigation_default_location(img))
        compat_notes.append(install_navigation_putname_select(img))
        compat_notes.append(install_fscommon_trash_closed_buffers(img))
        compat_notes.append(install_fontobjects_keep_family_set(img))
        compat_notes.extend(install_interrupt_wrappers_full_context(img))
        # F-26/F-27 are native fixes, applied with the B3 set (the 7100 builder skips them when present)
        compat_notes.append(install_inputdevices_name_from_record(img))
        compat_notes.append(install_devices_refnum0_badunit(img))
        # F-29 everywhere (no memory cost); F-28 sized for the machine (PCI and newer; the 7100 builder strips it)
        compat_notes.append(install_kernelcore_evnt_max(img))
        ceiling = ram_ceiling_mb or F28_DEFAULT_CEILING["gossamer" if gossamer else "pm7500"]
        if ceiling > 256:
            compat_notes.append(install_early_pool_for_ceiling(img, ceiling))

    gestalt_notes: list[dict] = []
    gestalt_pef = gestalt_hardware_pef.read_bytes() if gestalt_hardware_pef is not None else None
    if gestalt_pef is not None and hashlib.sha256(gestalt_pef).hexdigest() != CANONICAL_GESTALT_HW_SHA256:
        print(f"WARNING: {gestalt_hardware_pef} is not the canonical GestaltHardware.pef "
              f"({CANONICAL_GESTALT_HW_SHA256[:16]}...). The image will work but will not match the project's "
              f"fingerprints; use {CANONICAL_GESTALT_HW_PEF.relative_to(REPO_ROOT)}.", file=sys.stderr)
    if gestalt_pef is not None:
        gestalt_notes.append(install_gestalt_hardware_hook(img))

    bss_notes: list[dict] = []
    bss_pef = block_storage_server_pef.read_bytes() if block_storage_server_pef is not None else None
    if bss_pef is not None and hashlib.sha256(bss_pef).hexdigest() != CANONICAL_BSS_SHA256:
        print(f"WARNING: {block_storage_server_pef} is not the canonical BlockStorageServer.pef "
              f"({CANONICAL_BSS_SHA256[:16]}...). The image will work but will not match the project's "
              f"fingerprints; use {CANONICAL_BSS_PEF.relative_to(REPO_ROOT)}.", file=sys.stderr)
    if bss_pef is not None:
        bss_notes.append(install_block_storage_server(img, bss_pef))

    dst_res.parent.mkdir(parents=True, exist_ok=True)
    dst_res.write_bytes(bytes(img))
    if vectors_pef is not None:
        vectors_notes.append(add_blue_box_68k_vectors_file(dst_res, vectors_pef))
        img = bytearray(dst_res.read_bytes())
    if gestalt_pef is not None:
        gestalt_notes.append(add_library_file(dst_res, GESTALT_PATH, GESTALT_HARDWARE_LIB, gestalt_pef))
        img = bytearray(dst_res.read_bytes())
    keepsake_note: dict = {}
    if keepsake:    # always on for real builds; off only for the unit tests' 1 MB synthetic volumes
        pict = KEEPSAKE_PICT.read_bytes()
        if hashlib.sha256(pict).hexdigest() != KEEPSAKE_SHA256:
            raise ValueError(f"{KEEPSAKE_PICT} does not match its pinned hash ({KEEPSAKE_SHA256[:16]}...)")
        keepsake_note = add_keepsake_file(dst_res, pict)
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
        "gossamer_identity": gossamer_identity,
        "expand": expand_info,
        "b2s_patches": b2s_notes,
        "finder_menu_title": menu_title_note,
        "blue_box_68k_vectors": vectors_notes,
        "classic_compat": compat_notes,
        "gestalt_hardware": gestalt_notes,
        "block_storage_server": bss_notes,
        "keepsake": keepsake_note,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build Copland D11E4 B2-S (& Gossamer) golden image")
    parser.add_argument("--src", required=True, type=Path, help="Source B2 disk image")
    parser.add_argument("--out", type=Path, default=None, help="Output golden image path (Rule 15 safe)")
    parser.add_argument("--in-place", action="store_true", help="Explicitly allow modifying --src in place")
    parser.add_argument("--expand-mb", type=int, default=256, help="Expand APM/HFS volume to N MiB (0 to skip)")
    parser.add_argument("--gossamer", action="store_true", help="Also apply Beige G3 F-11..F-22 patches before expansion")
    parser.add_argument(
        "--perm-pool-2mb",
        dest="perm_pool_2mb",
        action="store_true",
        default=None,
        help="Force Mac OS Loader 2 MB permanent pool patch (default off on both machines; the patch stalls microkernel init)",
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
        "ProcessServer 'obit' interaction level. The current canonical library is refused: an image with it also "
        "needs D11E4's complete QuickTimeLib, so build that one with goldenpatch",
    )
    parser.add_argument(
        "--classic-compat",
        action="store_true",
        help="Beta B3 68K/classic compatibility fixes found by the native comparison (plan B3-NATIVE-CMP-01); "
        "currently D6: HILists HashMenuShadow nil-menuProc guard (no stale ResErr after GetMenu)",
    )
    parser.add_argument(
        "--gestalt-hardware",
        type=Path,
        default=None,
        metavar="PEF",
        help="D12: install the GestaltHardware library (build/pef/GestaltHardware.pef) next to Gestalt and make "
        "Gestalt's boot-time orphan table use machine-identity values derived from the running hardware",
    )
    parser.add_argument(
        "--block-storage-server",
        type=Path,
        default=None,
        metavar="PEF",
        help="G3: replace D11E4's BlockStorageServer with the project's D11E4-matching rebuild (canonical, "
        "tracked: config/pef/canonical/BlockStorageServer.pef)",
    )
    parser.add_argument(
        "--ram-ceiling-mb",
        type=int,
        default=None,
        metavar="MB",
        help="F-28 (with --classic-compat): size the early kernel pool for a machine with this much RAM at most "
        "(default 1024 for pm7500, 768 with --gossamer; 1280 for a 9500; 256 = no F-28)",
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
        gestalt_hardware_pef=args.gestalt_hardware,
        block_storage_server_pef=args.block_storage_server,
        ram_ceiling_mb=args.ram_ceiling_mb,
    )
    if args.json_report is not None:
        args.json_report.parent.mkdir(parents=True, exist_ok=True)
        args.json_report.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
