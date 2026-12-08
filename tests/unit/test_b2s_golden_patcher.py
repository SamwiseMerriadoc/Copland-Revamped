#!/usr/bin/env python3
"""
test_b2s_golden_patcher.py — Asset-free unit tests for tools/image-analysis/b2s_golden_patcher.py.

Synthesizes a valid APM + classic HFS disk image containing minimal Catalog/Extents B-trees and
synthetic files carrying the target PPC/PEF byte sequences, then verifies:
  1. Rule 15 non-destructive guard (src == dst without --in-place raises ValueError).
  2. HFS volume expansion (alloc-block repack, DDM/APM/MDB/AltMDB/VBM invariants, Catalog file fidelity).
  3. All B2-S baseline + F-01/F-02/F-04/F-05/F-06/F-23/F-24q pattern patches via HFS Catalog resolution.
  4. Duplicate-match safety guard and idempotent verify failure when already patched.
"""
from __future__ import annotations

import shutil
import hashlib
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_IMG_DIR = REPO_ROOT / "tools" / "image-analysis"
TOOLS_RE_DIR = REPO_ROOT / "tools" / "reverse-engineering"
for _d in (TOOLS_IMG_DIR, TOOLS_RE_DIR):
    if str(_d) not in sys.path:
        sys.path.insert(0, str(_d))

import b2s_golden_patcher as patcher
import patch_finder_fsobj_save as fsobj_patches
import patch_finder_list_loops as list_patches



# F-24q: QuickDraw InitializeCursors NULL stores onto 68K vectors 2/3 (two stw -> nop)
F24Q_BEFORE = bytes.fromhex("8061005c8083000438a0000a54a6801e90c4000880e1005c8107000454a5801e90a8000c")
F24Q_AFTER = bytes.fromhex("8061005c8083000438a0000a54a6801e6000000080e1005c8107000454a5801e60000000")

# F-23: Windows code+0x12bb4..0x12beb before/after (see b2s_golden_patcher.apply_b2s_patches)
F23_BEFORE = bytes.fromhex(
    "386000009861003838800001988100393861003c4800e69980410014"
    "90610044808100442c040000408200084800003c38c2552c30a607e4"
)
F23_AFTER = bytes.fromhex(
    "38000001b00100383800003c90010048380000009001004c90010080"
    "3861003c4800e68d80410014906100442c0300004182003838a25d10"
)
F23B_PREFIXES = ("392100403880676e3c846272", "3921004038806e643c846f62",
                 "392100903880676e3c846272", "3921009038806e643c846f62")
F23B_OLD, F23B_NEW = bytes.fromhex("38a070653ca57479"), bytes.fromhex("38a06e633ca57267")

def _make_synthetic_mem_allocator_globals() -> bytes:
    """Build a minimal valid PEF container matching MemAllocatorGlobals layout."""
    # Exports (ordered by hash slot = 1 bucket, 5 symbols)
    names = [
        ("ggKernelResidentBigBlockSpace", 0x00000008),
        ("ggKernelResidentPageSpace", 0x00040008),
        ("ggResidentBigBlockSpace", 0x00080008),
        ("ggResidentPageSpace", 0x000C0008),
        ("ggDefaultGlobalSysAllocator", 0x00000000),
    ]
    str_tbl = bytearray()
    offs = []
    for nm, val in names:
        offs.append((len(str_tbl), val))
        str_tbl.extend(nm.encode("ascii") + b"\x00")
    while len(str_tbl) % 4:
        str_tbl.append(0)

    hdr_sz = 56
    str_off = hdr_sz
    eh_off = str_off + len(str_tbl)
    eh_p = 0
    slot_tbl = struct.pack(">I", (len(names) << 18) | 0)
    key_tbl = b"\x00\x00\x00\x00" * len(names)
    sym_tbl = bytearray()
    for noff, val in offs:
        sym_tbl.extend(struct.pack(">IIH", (1 << 24) | noff, val, 0))
    loader = bytearray(
        struct.pack(">iIiIiIIIIIIIII", -1, 0, -1, 0, -1, 0, 0, 0, 0, hdr_sz, str_off, eh_off, eh_p, len(names))
    )
    loader.extend(str_tbl)
    loader.extend(slot_tbl)
    loader.extend(key_tbl)
    loader.extend(sym_tbl)

    loader_off = 0x60
    pidata_off = loader_off + len(loader)
    pef = bytearray(pidata_off + 16)
    pef[0:40] = struct.pack(">8s4sIIIIIHHI", b"Joy!peff", b"pwpc", 1, 0, 0, 0, 0, 2, 1, 0)
    pef[40:68] = struct.pack(">iIIIIIBBBB", -1, 0, 0x00100008, 4, 1, pidata_off, 2, 5, 4, 0)
    pef[68:96] = struct.pack(">iIIIIIBBBB", -1, 0, 0, 0, len(loader), loader_off, 4, 4, 2, 0)
    pef[loader_off : loader_off + len(loader)] = loader
    pef[pidata_off] = 0x04
    return bytes(pef)


def _make_synthetic_mem_allocators(real_sites: bool = False) -> bytes:
    """Build a minimal valid PEF container with 5 `lis rX, 4` instructions in sec[0] (packed, or at the D11E4
    code offsets with real_sites: lis r6 / lis r10 at the F-28 early-pool sites 0x440C / 0x442C)."""
    sec0_off = 128
    opcodes = [0x3D000004, 0x3CC00004, 0x3D400004, 0x3CE00004, 0x3D600004]
    if real_sites:
        code = bytearray(0x4700)
        for site, w in zip((0x908, 0x440C, 0x442C, 0x44C8, 0x44E8), opcodes):
            struct.pack_into(">I", code, site, w)
        code = bytes(code)
    else:
        code = b"".join(struct.pack(">I", w) for w in opcodes)
    pef = bytearray(sec0_off + len(code))
    pef[0:40] = struct.pack(">8s4sIIIIIHHI", b"Joy!peff", b"pwpc", 1, 0, 0, 0, 0, 2, 0, 0)
    pef[40:68] = struct.pack(">iIIIIIBBBB", -1, 0, len(code), len(code), len(code), sec0_off, 0, 4, 4, 0)
    pef[68:96] = struct.pack(">iIIIIIBBBB", -1, 0, 0, 0, 0, 0, 4, 4, 2, 0)
    pef[sec0_off:] = code
    return bytes(pef)


def _pack_ct_dir_rec(par_id: int, name: str, dir_id: int) -> bytes:
    """Pack a Catalog B-tree directory key+record."""
    nb = name.encode("mac_roman")
    klen = 6 + len(nb)
    rec = bytearray()
    rec.append(klen)
    rec.append(0)
    rec.extend(struct.pack(">I", par_id))
    rec.append(len(nb))
    rec.extend(nb)
    if len(rec) % 2:
        rec.append(0)
    data = bytearray(70)
    data[0] = 1  # cdrType = directory
    struct.pack_into(">I", data, 6, dir_id)
    rec.extend(data)
    return bytes(rec)


def _pack_ct_file_rec(
    par_id: int,
    name: str,
    cnid: int,
    d_lg: int,
    d_py: int,
    r_lg: int,
    r_py: int,
    d_exts: list[tuple[int, int]],
    r_exts: list[tuple[int, int]],
) -> bytes:
    """Pack a Catalog B-tree file key+record."""
    nb = name.encode("mac_roman")
    klen = 6 + len(nb)
    rec = bytearray()
    rec.append(klen)
    rec.append(0)
    rec.extend(struct.pack(">I", par_id))
    rec.append(len(nb))
    rec.extend(nb)
    if len(rec) % 2:
        rec.append(0)
    data = bytearray(102)
    data[0] = 2  # cdrType = file
    struct.pack_into(">I", data, 20, cnid)
    struct.pack_into(">II", data, 26, d_lg, d_py)
    struct.pack_into(">II", data, 36, r_lg, r_py)
    flat_d = [v for pair in (d_exts + [(0, 0)] * 3)[:3] for v in pair]
    flat_r = [v for pair in (r_exts + [(0, 0)] * 3)[:3] for v in pair]
    struct.pack_into(">6H", data, 74, *flat_d)
    struct.pack_into(">6H", data, 86, *flat_r)
    rec.extend(data)
    return bytes(rec)


def _build_synthetic_copland_disk(mem_allocators: bytes | None = None) -> bytes:
    """Construct a valid 512 KiB APM + classic HFS disk image with synthetic Copland target files."""
    total_secs = 1024  # 512 KiB
    hfs_start = 16
    part_secs = total_secs - hfs_start
    al_blk_siz = 512
    vbm_secs = 1
    al_bl_st = 4  # boot0(0), boot1(1), MDB(2), VBM(3)
    nm_al_blks = part_secs - al_bl_st - 2

    img = bytearray(total_secs * 512)
    # DDM
    struct.pack_into(">2sHI", img, 0, b"ER", 512, total_secs)
    # PM[1] partition_map
    struct.pack_into(">2sHIII32s32sIII", img, 512, b"PM", 0, 2, 1, hfs_start - 1, b"Apple", b"Apple_partition_map", 0, hfs_start - 1, 0x33)
    # PM[2] Apple_HFS
    struct.pack_into(">2sHIII32s32sIII", img, 1024, b"PM", 0, 2, hfs_start, part_secs, b"SynthHD", b"Apple_HFS", 0, part_secs, 0x37)

    hfs_base = hfs_start * 512
    img[hfs_base : hfs_base + 2] = b"LK"
    ab_base = hfs_base + al_bl_st * 512

    # 1 block XT (empty) at blk 0
    xt = bytearray(1024)
    xt[8] = 0x01  # header node
    struct.pack_into(">H", xt, 10, 3)
    struct.pack_into(">HIIIIHH", xt, 14, 0, 0, 0, 0, 0, 512, 7)
    struct.pack_into(">II", xt, 36, 2, 1)  # bthNNodes=2, bthFree=1
    xt[256] = 0x80
    struct.pack_into(">HHHH", xt, 504, 512, 248, 120, 14)

    # Catalog B-tree: node 0 header + leaf nodes 1..2 (enough for dirs + 10 files)
    ct_files = [
        (20, "Timer", 100, b"\x00\x00" + bytes.fromhex("80e2ffe830a702a830c702c0310702c8") + b"\xaa\xbb"),
        (20, "OpenTptAppleTalkLib", 101, b"\x00\x00" + bytes.fromhex("2c870000418600188062ffe43083000c48001ab98041001448000af4") + b"\xaa\xbb"),
        (
            10,
            "Mac OS Loader",
            101,
            bytes.fromhex(
                "3c80000138a010004bffe249906100383c8000017c8466707c84019480a2fed8"
                "9085000038c2423480e6000090e1003c3d00000139200004"
            )
            + b"\x60\x00\x00\x00"
            + bytes.fromhex("3c8000013ca0000138e00040"),
        ),
        (20, "MemAllocatorGlobals", 102, _make_synthetic_mem_allocator_globals()),
        (20, "MemAllocators", 103, mem_allocators or _make_synthetic_mem_allocators()),
        (20, "Quickdraw", 104, bytes.fromhex("80610068280300004182000848000034") + b"\x00" * 8 + F24Q_BEFORE),
        (
            10,
            "Finder",
            105,
            bytes.fromhex("80030028280000004182001c80630028")
            + b"\x00\x00"
            + bytes.fromhex("28170000408200147f83e378388005b74bf4c6bd")
            + b"".join(b"\x00\x00" + p[3] for p in list_patches.PATCHES + fsobj_patches.PATCHES),
        ),
        (
            30,
            "Windows",
            106,
            bytes.fromhex("28030000418200188081005838a0ffff7c84284041860008")
            + b"\x00" * 16
            + bytes.fromhex("2c0300004082000c8061003848000018")
            + b"\x00" * 16
            + bytes.fromhex("8081003828040000418200084800004438c2203c30a60938")
            + b"\x00" * 16
            + F23_BEFORE
            + b"".join(b"\x00" * 8 + bytes.fromhex(pre) + F23B_OLD for pre in F23B_PREFIXES),
        ),
        (20, "IconServer", 107, bytes.fromhex("88c5001f2f860000409e003c")),
        (20, "Navigation", 108, bytes.fromhex("88c5001f2f860000409e003c")),
        (20, "Dialogs", 109, bytes.fromhex("a083003a2c0400004081000848000034")),
    ]

    recs = [
        _pack_ct_dir_rec(1, "SynthHD", 2),
        _pack_ct_dir_rec(2, "Mac OS Folder", 10),
        _pack_ct_dir_rec(10, "System Libraries", 20),
        _pack_ct_dir_rec(20, "Windows", 30),
    ]

    # Allocate XT at blk [0..2), CT at blk [2..10), files starting at blk 10
    next_blk = 10
    for par, name, cnid, payload in ct_files:
        cnt = (len(payload) + al_blk_siz - 1) // al_blk_siz
        st = next_blk
        img[ab_base + st * al_blk_siz : ab_base + st * al_blk_siz + len(payload)] = payload
        next_blk += cnt
        recs.append(_pack_ct_file_rec(par, name, cnid, len(payload), cnt * al_blk_siz, 0, 0, [(st, cnt)], []))

    # Pack records into 512 B leaf nodes (nodes 1..N)
    def _finish_leaf(items: list[bytes]) -> bytearray:
        node = bytearray(512)
        node[8] = 0xFF
        node[9] = 1
        struct.pack_into(">H", node, 10, len(items))
        p = 14
        offs = []
        for cr in items:
            offs.append(p)
            node[p : p + len(cr)] = cr
            p += len(cr)
        offs.append(p)
        for idx, off in enumerate(offs):
            struct.pack_into(">H", node, 512 - 2 * (idx + 1), off)
        return node

    leaf_nodes: list[bytearray] = []
    cur_recs: list[bytes] = []
    cur_pos = 14
    for r in recs:
        if cur_recs and cur_pos + len(r) + (len(cur_recs) + 2) * 2 > 512:
            leaf_nodes.append(_finish_leaf(cur_recs))
            cur_recs = [r]
            cur_pos = 14 + len(r)
        else:
            cur_recs.append(r)
            cur_pos += len(r)
    if cur_recs:
        leaf_nodes.append(_finish_leaf(cur_recs))

    for i in range(len(leaf_nodes)):
        flink = i + 2 if i + 1 < len(leaf_nodes) else 0
        blink = i if i > 0 else 0
        struct.pack_into(">II", leaf_nodes[i], 0, flink, blink)

    total_ct_nodes = 8  # 4096 B
    hdr_node = bytearray(512)
    hdr_node[8] = 0x01
    struct.pack_into(">H", hdr_node, 10, 3)
    struct.pack_into(">HIIIIHH", hdr_node, 14, 1, 1, len(recs), 1, len(leaf_nodes), 512, 37)
    struct.pack_into(">II", hdr_node, 36, total_ct_nodes, total_ct_nodes - 1 - len(leaf_nodes))
    for ni in range(1 + len(leaf_nodes)):
        hdr_node[256 + (ni >> 3)] |= 0x80 >> (ni & 7)
    struct.pack_into(">HHHH", hdr_node, 504, 512, 248, 120, 14)

    ct = bytearray(total_ct_nodes * 512)
    ct[:512] = hdr_node
    for i, ln in enumerate(leaf_nodes):
        ct[(i + 1) * 512 : (i + 2) * 512] = ln

    img[ab_base : ab_base + len(xt)] = xt
    img[ab_base + 2 * al_blk_siz : ab_base + 2 * al_blk_siz + len(ct)] = ct

    for b in range(next_blk):
        img[hfs_base + 3 * 512 + (b >> 3)] |= 0x80 >> (b & 7)

    mdb = bytearray(162)
    mdb[0:2] = b"BD"
    struct.pack_into(">H", mdb, 10, 0x0100)  # clean unmount
    struct.pack_into(">H", mdb, 14, 3)
    struct.pack_into(">H", mdb, 16, next_blk)
    struct.pack_into(">H", mdb, 18, nm_al_blks)
    struct.pack_into(">I", mdb, 20, al_blk_siz)
    struct.pack_into(">I", mdb, 24, 2048)
    struct.pack_into(">H", mdb, 28, al_bl_st)
    struct.pack_into(">I", mdb, 30, 200)
    struct.pack_into(">H", mdb, 34, nm_al_blks - next_blk)
    vn = b"SynthHD"
    mdb[36] = len(vn)
    mdb[37 : 37 + len(vn)] = vn
    struct.pack_into(">HII", mdb, 82, 3, len(ct_files), 3)
    struct.pack_into(">I6H", mdb, 130, len(xt), 0, 2, 0, 0, 0, 0)
    struct.pack_into(">I6H", mdb, 146, len(ct), 2, 8, 0, 0, 0, 0)

    img[hfs_base + 1024 : hfs_base + 1024 + 162] = mdb
    img[hfs_base + (part_secs - 2) * 512 : hfs_base + (part_secs - 2) * 512 + 162] = mdb
    return bytes(img)


class B2SGoldenPatcherTests(unittest.TestCase):
    """Asset-free tests covering HFS expansion, Rule 15 safety, and catalog-resolved patches."""

    def test_rule15_refuses_in_place_by_default(self) -> None:
        with tempfile.TemporaryDirectory(prefix="test_b2s_r15_") as td:
            src = Path(td) / "disk.img"
            src.write_bytes(_build_synthetic_copland_disk())
            with self.assertRaises(ValueError):
                patcher.build_golden_image(src=src, dst=src, in_place=False, expand_mb=1)
            with self.assertRaises(ValueError):
                patcher.build_golden_image(src=src, dst=None, in_place=False, expand_mb=1)

    def test_expand_and_apply_all_b2s_patches_on_synthetic_image(self) -> None:
        with tempfile.TemporaryDirectory(prefix="test_b2s_full_") as td:
            src = Path(td) / "src_512k.img"
            dst = Path(td) / "dst_1m_b2s.img"
            src.write_bytes(_build_synthetic_copland_disk())
            src_before = src.read_bytes()

            report = patcher.build_golden_image(src=src, dst=dst, expand_mb=1, gossamer=False, keepsake=False)

            self.assertEqual(src.read_bytes(), src_before)
            self.assertEqual(report["expand"]["old_size_bytes"], 512 * 1024)
            self.assertEqual(report["expand"]["new_size_bytes"], 1024 * 1024)
            self.assertEqual(report["expand"]["new_al_blk_siz"], 4096)
            self.assertEqual(report["expand"]["repacked_files"], 11)

            out_img = bytearray(dst.read_bytes())
            vol = patcher.parse_hfs_volume(out_img)
            self.assertEqual(vol.ddm_blk_count, 2048)
            self.assertEqual(vol.dr_al_blk_siz, 4096)

            ct = patcher.read_fork(out_img, vol, vol.ct_exts, vol.ct_fl_sz)
            _, files = patcher._parse_catalog_raw(ct)
            by_name = {f.name: f for f in files}

            # Verify MemAllocatorGlobalssec[0].totalSize & exported spaces updated
            mag = patcher.read_fork(out_img, vol, by_name["MemAllocatorGlobals"].d_exts, by_name["MemAllocatorGlobals"].d_lg_len)
            self.assertEqual(struct.unpack(">I", mag[48:52])[0], 0x00400008)

            # Verify MemAllocators now uses 1 MB (0x0010) instead of 256 KB (0x0004)
            ma = patcher.read_fork(out_img, vol, by_name["MemAllocators"].d_exts, by_name["MemAllocators"].d_lg_len)
            self.assertNotIn(b"\x00\x04", ma[128:])

            # Verify F-01, F-02, F-04a/b, F-05, F-06
            qd = patcher.read_fork(out_img, vol, by_name["Quickdraw"].d_exts, by_name["Quickdraw"].d_lg_len)
            self.assertIn(bytes.fromhex("418202fc"), qd)

            # Verify F-24q (QuickDraw InitializeCursors stores no longer hit the 68K vectors)
            self.assertIn(F24Q_AFTER, qd)
            self.assertNotIn(F24Q_BEFORE, qd)
            # Verify F-23 (DefaultNudgeWindowHandler ProcessInfoRec initialisation)
            win = patcher.read_fork(out_img, vol, by_name["Windows"].d_exts, by_name["Windows"].d_lg_len)
            self.assertIn(F23_AFTER, win)
            self.assertNotIn(F23_BEFORE, win)
            for pre in F23B_PREFIXES:
                self.assertIn(bytes.fromhex(pre) + F23B_NEW, win)
                self.assertNotIn(bytes.fromhex(pre) + F23B_OLD, win)

            # Idempotency check: re-patching an already patched golden image fails loudly
            dst2 = Path(td) / "dst_again.img"
            with self.assertRaises(ValueError):
                patcher.build_golden_image(src=dst, dst=dst2, expand_mb=0, gossamer=False, keepsake=False)


class FSCommonTrashClosedBuffersTests(unittest.TestCase):
    """Truncate-and-rewrite data loss (Option 3): TrashBlockRange no longer returns early on an empty fork queue."""

    FSCOMMON = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__FSCommon.pef"

    def test_branch_words(self):
        # beq cr1,+0xC and b +0xC reach the same target (the block loop at +0x1760C)
        self.assertEqual(patcher.FSCOMMON_TRASH_EXIT_OLD & 0xFFFC, 0xC)
        self.assertEqual(patcher.FSCOMMON_TRASH_EXIT_NEW, patcher._ppc_branch(0x17600, 0x1760C, False))

    def test_refuses_unknown_fscommon(self):
        with self.assertRaises(ValueError):
            patcher.fscommon_trash_closed_buffers_pef(b"Joy!peffpwpc" + bytes(200))

    @unittest.skipUnless(FSCOMMON.exists(), "D11E4 FSCommon not extracted (local only)")
    def test_real_fscommon(self):
        old = self.FSCOMMON.read_bytes()
        new = patcher.fscommon_trash_closed_buffers_pef(old)
        self.assertEqual(len(new), len(old))
        diff = [i for i in range(len(old)) if old[i] != new[i]]
        code_off = struct.unpack(">I", old[60:64])[0]
        site = code_off + patcher.FSCOMMON_TRASH_EXIT
        self.assertTrue(diff and min(diff) >= site and max(diff) < site + 4)
        self.assertEqual(struct.unpack(">I", new[site : site + 4])[0], 0x4800000C)


class FontObjectsKeepFamilySetTests(unittest.TestCase):
    """ResEdit text (Option 1): NewFontFamilySet keeps the replaced family record instead of freeing it."""

    FONTOBJECTS = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__FontObjectsBundle.pef"

    def test_words(self):
        self.assertEqual(patcher.FONTOBJECTS_FREE_OLD[:1], b"\x48")   # bl (MemDbgDisposeVariable)
        self.assertEqual(patcher.FONTOBJECTS_FREE_OLD[4:], bytes.fromhex("80410014"))   # lwz r2,20(r1)
        self.assertEqual(patcher.FONTOBJECTS_FREE_NEW, bytes.fromhex("60000000") * 2)

    def test_refuses_unknown_fontobjects(self):
        with self.assertRaises(ValueError):
            patcher.fontobjects_keep_family_set_pef(b"Joy!peffpwpc" + bytes(200))

    @unittest.skipUnless(FONTOBJECTS.exists(), "D11E4 FontObjectsBundle not extracted (local only)")
    def test_real_fontobjects(self):
        old = self.FONTOBJECTS.read_bytes()
        new = patcher.fontobjects_keep_family_set_pef(old)
        self.assertEqual(len(new), len(old))
        diff = [i for i in range(len(old)) if old[i] != new[i]]
        code_off = struct.unpack(">I", old[60:64])[0]
        site = code_off + patcher.FONTOBJECTS_FREE_SITE
        self.assertTrue(diff and min(diff) >= site and max(diff) < site + 8)
        self.assertEqual(new[site : site + 8], patcher.FONTOBJECTS_FREE_NEW)


class FBB8InterruptWrapperTests(unittest.TestCase):
    """FBB-8: SoundBundle and Retrace interrupt wrappers save/restore all 17 emulator registers (mask -1)."""

    BIN = REPO_ROOT / "build/ghidra/bin"
    CASES = [("System_Libraries__SoundBundle.pef", "soundbundle_full_context_pef", "SOUNDBUNDLE_MASK_SITES"),
             ("System_Libraries__Retrace.pef", "retrace_full_context_pef", "RETRACE_MASK_SITES")]

    def test_words(self):
        self.assertEqual(patcher.WRAPPER_MASK_OLD, bytes.fromhex("38604f0f"))   # li r3,0x4F0F
        self.assertEqual(patcher.WRAPPER_MASK_NEW, bytes.fromhex("3860ffff"))   # li r3,-1

    def test_refuses_unknown(self):
        for _, fn, _ in self.CASES:
            with self.assertRaises(ValueError):
                getattr(patcher, fn)(b"Joy!peffpwpc" + bytes(200))

    def test_real(self):
        for name, fn, k in self.CASES:
            path = self.BIN / name
            if not path.exists():
                self.skipTest(f"{name} not extracted (local only)")
            old = path.read_bytes()
            new = getattr(patcher, fn)(old)
            code_off = struct.unpack(">I", old[60:64])[0]
            sites = [code_off + s for s in getattr(patcher, k)]
            diff = [i for i in range(len(old)) if old[i] != new[i]]
            self.assertEqual(len(new), len(old))
            self.assertTrue(diff and all(any(s <= i < s + 4 for s in sites) for i in diff))
            for s in sites:
                self.assertEqual(new[s : s + 4], patcher.WRAPPER_MASK_NEW)


class F26F27NativeFixTests(unittest.TestCase):
    """F-26 (InputDevicesServer entry names) and F-27 (Devices refNum 0 -> badUnitErr), ported from the 7100 builder."""

    BIN = REPO_ROOT / "build/ghidra/bin"
    CASES = [("Hardware_Support__InputDevicesServer.pef", "inputdevices_name_from_record_pef", "INPUTDEVICES_NAME"),
             ("System_Libraries__Devices.pef", "devices_refnum0_badunit_pef", "DEVICES_REFNUM0")]

    def test_same_size_replacements(self):
        for _, _, k in self.CASES:
            self.assertEqual(len(getattr(patcher, k + "_OLD")), len(getattr(patcher, k + "_NEW")))

    def test_refuses_unknown(self):
        for _, fn, _ in self.CASES:
            with self.assertRaises(ValueError):
                getattr(patcher, fn)(b"Joy!peffpwpc" + bytes(200))

    def test_real(self):
        for name, fn, k in self.CASES:
            path = self.BIN / name
            if not path.exists():
                self.skipTest(f"{name} not extracted (local only)")
            old = path.read_bytes()
            new = getattr(patcher, fn)(old)
            site = struct.unpack(">I", old[60:64])[0] + getattr(patcher, k + "_SITE")
            span = len(getattr(patcher, k + "_NEW"))
            diff = [i for i in range(len(old)) if old[i] != new[i]]
            self.assertEqual(len(new), len(old))
            self.assertTrue(diff and min(diff) >= site and max(diff) < site + span)
            self.assertEqual(new[site : site + span], getattr(patcher, k + "_NEW"))



class HIListsMenuProcGuardTests(unittest.TestCase):
    """D6: HILists HashMenuShadow nil-menuProc guard (code-section growth + stub)."""

    @staticmethod
    def _synthetic_pef() -> bytes:
        # header (40) + 3 section headers (84): loader (kind 4) first, then code (kind 0), then data (kind 2)
        loader, code, data = b"L" * 16, bytes(range(32)), b"D" * 12
        off_l, off_c = 40 + 84, 40 + 84 + len(loader)
        off_d = off_c + len(code)
        hdr = bytearray(b"Joy!peffpwpc" + b"\0" * 28)
        struct.pack_into(">H", hdr, 32, 3)
        def sec(kind: int, size: int, off: int) -> bytes:
            return struct.pack(">iIIIIIBBBB", -1, 0, size, size, size, off, kind, 4, 0, 0)
        return bytes(hdr) + sec(4, 16, off_l) + sec(0, 32, off_c) + sec(2, 12, off_d) + loader + code + data

    def test_grow_code_section_moves_later_sections_only(self) -> None:
        pef = self._synthetic_pef()
        new, at = patcher.pef_grow_code_section(pef, b"\x60\0\0\0" * 4)
        self.assertEqual(at, 32)
        hdr = lambda b, i: struct.unpack(">iIIIII", b[40 + 28 * i : 64 + 28 * i])  # noqa: E731
        self.assertEqual(hdr(new, 0)[5], hdr(pef, 0)[5])             # loader before code: unchanged
        self.assertEqual(hdr(new, 1)[2:5], (48, 48, 48))               # code grew by 16
        self.assertEqual(hdr(new, 2)[5], hdr(pef, 2)[5] + 16)          # data moved down
        c_off, d_off = hdr(new, 1)[5], hdr(new, 2)[5]
        self.assertEqual(new[c_off : c_off + 32], bytes(range(32)))
        self.assertEqual(new[c_off + 32 : c_off + 48], b"\x60\0\0\0" * 4)
        self.assertEqual(new[d_off : d_off + 12], b"D" * 12)

    def test_refuses_unknown_hilists(self) -> None:
        with self.assertRaises(ValueError):
            patcher.hilists_menuproc_guard_pef(self._synthetic_pef())

    @unittest.skipUnless((REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__HIPanelsBundle__HILists.pef")
                         .exists(), "D11E4 HILists not extracted locally (Apple binary, not tracked)")
    def test_real_hilists_stub_and_call(self) -> None:
        old = (REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__HIPanelsBundle__HILists.pef").read_bytes()
        new, stub = patcher.hilists_menuproc_guard_pef(old)
        self.assertEqual(len(new), len(old) + 16)
        self.assertEqual(stub, 0xBEDC)
        code_off = struct.unpack(">I", new[60:64])[0]
        word = lambda o: struct.unpack(">I", new[code_off + o : code_off + o + 4])[0]  # noqa: E731
        self.assertEqual([word(stub), word(stub + 4), word(stub + 8)], [0x90410014, 0x2C030000, 0x4D820020])
        b = word(stub + 12)                                            # b <GetResInfo glue>
        disp = b & 0x03FFFFFC
        disp -= 0x04000000 if disp & 0x02000000 else 0
        self.assertEqual((b >> 26, b & 3, stub + 12 + disp), (18, 0, 0xBDC0))
        bl = word(0xB300)                                              # bl stub
        disp = bl & 0x03FFFFFC
        self.assertEqual((bl >> 26, bl & 3, 0xB300 + disp), (18, 1, stub))
        self.assertEqual(new[code_off : code_off + 0xB300], old[code_off : code_off + 0xB300])
        self.assertEqual(new[code_off + 0xB304 : code_off + 0xBEDC], old[code_off + 0xB304 : code_off + 0xBEDC])
        self.assertEqual(new[code_off + 0xBEDC + 16 :], old[code_off + 0xBEDC :])   # data + rest moved intact


class FilesZeroWriteTests(unittest.TestCase):
    """D3: Files WriteComn zero-length write stub."""

    FILES = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__Files.pef"

    def test_refuses_unknown_files(self) -> None:
        with self.assertRaises(ValueError):
            patcher.files_zero_write_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_branches_resolve(self) -> None:
        words = struct.unpack(">26I", patcher._files_zero_write_stub(0x1000))
        self.assertEqual(words[0], 0x90410014)                         # stw r2,0x14(r1)
        self.assertEqual(words[3] & 0xFFFF0000, 0x40820000)            # bne -> glue
        self.assertEqual(0x1000 + 12 + (words[3] & 0xFFFC), 0x1000 + 4 * 25)
        self.assertEqual(words[24], 0x4E800020)                        # blr
        b = words[25]
        disp = b & 0x03FFFFFC
        disp -= 0x04000000 if disp & 0x02000000 else 0
        self.assertEqual(0x1000 + 4 * 25 + disp, patcher.FILES_STREAMWRITE_GLUE)

    @unittest.skipUnless(FILES.exists(), "D11E4 Files not extracted locally (Apple binary, not tracked)")
    def test_real_files_call_redirected(self) -> None:
        old = self.FILES.read_bytes()
        new, stub = patcher.files_zero_write_pef(old)
        self.assertEqual(len(new), len(old) + 104)
        code_off = struct.unpack(">I", new[60:64])[0]
        bl = struct.unpack(">I", new[code_off + 0x13420 : code_off + 0x13424])[0]
        self.assertEqual((bl >> 26, bl & 3, 0x13420 + (bl & 0x03FFFFFC)), (18, 1, stub))
        self.assertEqual(new[code_off : code_off + 0x13420], old[code_off : code_off + 0x13420])


class HFSMappedAppendTests(unittest.TestCase):
    """D2 option A: HFSFileSystem mapped-fork append stubs."""

    HFS = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__HFSFileSystem.pef"

    def test_refuses_unknown_hfs(self) -> None:
        with self.assertRaises(ValueError):
            patcher.hfsfs_mapped_append_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_layout(self) -> None:
        code, entry = patcher._hfsfs_mapped_append_stubs(0x1000)
        self.assertEqual(len(code) % 4, 0)
        self.assertEqual(entry["P1"], 0x1000)
        word = lambda o: struct.unpack(">I", code[o - 0x1000 : o - 0x1000 + 4])[0]  # noqa: E731
        self.assertEqual(word(entry["P1"]), 0x90C5002C)               # replaced stw kept
        self.assertEqual(word(entry["P2"]), 0x81010054)               # replaced lwz kept
        self.assertEqual(word(entry["P4"]), 0x28850000)               # replaced cmplwi kept

    @unittest.skipUnless(HFS.exists(), "D11E4 HFSFileSystem not extracted locally (Apple binary, not tracked)")
    def test_real_hfs_sites_redirected(self) -> None:
        old = self.HFS.read_bytes()
        new, entry = patcher.hfsfs_mapped_append_pef(old)
        self.assertEqual(len(new), len(old) + len(patcher._hfsfs_mapped_append_stubs(0)[0]))
        code_off = struct.unpack(">I", new[60:64])[0]
        for name, (off, _) in patcher.HFSFS_SITES.items():
            w = struct.unpack(">I", new[code_off + off : code_off + off + 4])[0]
            target = off + (w & 0x03FFFFFC)
            self.assertEqual(target, entry[name.split("_")[0]], name)


class ProcessesExitHookTests(unittest.TestCase):
    """D13: Processes _eExitToShell cleanup hook (GX clients of the quitting classic application)."""

    PROCESSES = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__Processes.pef"

    def test_refuses_unknown_processes(self) -> None:
        with self.assertRaises(ValueError):
            patcher.processes_exit_hook_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_layout(self) -> None:
        stub = 0x47A4
        words = struct.unpack(">17I", patcher._processes_exit_hook_stub(stub))
        self.assertEqual(words[3], 0x81820000 | patcher.PROCESSES_EXIT_HOOK_DISP)   # library checks this word
        self.assertEqual(words[5], 0x4182001C)                                      # beq skips call and r2 reload
        self.assertEqual(5 * 4 + 0x1C, 12 * 4)                                      # -> addi r1,r1,64
        self.assertEqual(words[12], 0x38210040)
        self.assertEqual(words[15], 0x7C0802A6)                                     # replayed mflr r0
        disp = words[16] & 0x03FFFFFC
        disp -= 0x04000000 if disp & 0x02000000 else 0
        self.assertEqual(stub + 4 * 16 + disp, patcher.PROCESSES_EXIT_TO_SHELL + 4)

    def test_data_zero_fill_grows_total_only(self) -> None:
        pef = HIListsMenuProcGuardTests._synthetic_pef()
        new, slot = patcher.pef_grow_data_zero_fill(pef, 4)
        self.assertEqual(len(new), len(pef))
        self.assertEqual(slot % 4, 0)

    @unittest.skipUnless(PROCESSES.exists(), "D11E4 Processes not extracted locally (Apple binary, not tracked)")
    def test_real_processes_entry_redirected(self) -> None:
        old = self.PROCESSES.read_bytes()
        new, stub, slot = patcher.processes_exit_hook_pef(old)
        self.assertEqual((stub, slot), (0x47A4, 0x262C))
        self.assertEqual(len(new), len(old) + 17 * 4)
        code_off = struct.unpack(">I", new[60:64])[0]
        b = struct.unpack(">I", new[code_off + 0x12A4 : code_off + 0x12A8])[0]
        self.assertEqual((b >> 26, b & 3, 0x12A4 + (b & 0x03FFFFFC)), (18, 0, stub))
        self.assertEqual(new[code_off + 0x12A8 : code_off + 0x47A4], old[code_off + 0x12A8 : code_off + 0x47A4])


class ResourcesTermCloseTests(unittest.TestCase):
    """D5: Resources TERM closes each still-open fork (bl DisposeFile -> bl RsrcFile_Close)."""

    RESOURCES = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__Resources.pef"

    def test_refuses_unknown_resources(self) -> None:
        with self.assertRaises(ValueError):
            patcher.resources_term_close_pef(HIListsMenuProcGuardTests._synthetic_pef())

    @unittest.skipUnless(RESOURCES.exists(), "D11E4 Resources not extracted locally (Apple binary, not tracked)")
    def test_real_resources_one_branch_changed(self) -> None:
        old = self.RESOURCES.read_bytes()
        new = patcher.resources_term_close_pef(old)
        self.assertEqual(len(new), len(old))
        code_off = struct.unpack(">I", new[60:64])[0]
        call = code_off + patcher.RESOURCES_TERM_DISPOSE_CALL
        diff = [i for i in range(len(old)) if old[i] != new[i]]
        self.assertTrue(diff and all(call <= i < call + 4 for i in diff))
        for buf, target in ((old, patcher.RESOURCES_DISPOSE_FILE), (new, patcher.RESOURCES_RSRCFILE_CLOSE)):
            b = struct.unpack(">I", buf[call : call + 4])[0]
            self.assertEqual((b >> 26, b & 3), (18, 1))
            self.assertEqual(patcher.RESOURCES_TERM_DISPOSE_CALL + (b & 0x03FFFFFC), target)
        rc = code_off + patcher.RESOURCES_RSRCFILE_CLOSE
        self.assertEqual(new[rc : rc + 4], bytes.fromhex("7c0802a6"))           # RsrcFile_Close entry


class ResourcesShadowMapTests(unittest.TestCase):
    """Disinfectant A-09: Resources NewFile builds valid empty shadow maps (typeListOffset 28, nameListOffset 30)."""

    RESOURCES = ResourcesTermCloseTests.RESOURCES

    def test_refuses_unknown_resources(self) -> None:
        with self.assertRaises(ValueError):
            patcher.resources_shadow_map_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_replacement_is_same_length_and_keeps_r11_zero(self) -> None:
        self.assertEqual(len(patcher.RESOURCES_SHADOW_NEW), len(patcher.RESOURCES_SHADOW_OLD))
        self.assertEqual(len(patcher.RESOURCES_SHADOW_NEW), 14 * 4)
        words = struct.unpack(">14I", patcher.RESOURCES_SHADOW_NEW)
        # r11 (0, reused by the stores after the block) is only ever a source: no instruction targets it
        self.assertFalse(any(((w >> 21) & 31) == 11 and (w >> 26) in (14, 15, 32) for w in words))
        self.assertIn(0xB18A0018, words)   # sth r12,0x18(r10): typeListOffset
        self.assertIn(0xB18A001A, words)   # sth r12,0x1A(r10): nameListOffset

    @unittest.skipUnless(RESOURCES.exists(), "D11E4 Resources not extracted locally (Apple binary, not tracked)")
    def test_real_resources_original_and_after_d5(self) -> None:
        old = self.RESOURCES.read_bytes()
        code_off = struct.unpack(">I", old[60:64])[0]
        at = code_off + patcher.RESOURCES_SHADOW_STORES
        for base in (old, patcher.resources_term_close_pef(old)):
            new = patcher.resources_shadow_map_pef(base)
            self.assertEqual(len(new), len(base))
            diff = [i for i in range(len(base)) if base[i] != new[i]]
            self.assertTrue(diff and all(at <= i < at + 56 for i in diff))
            self.assertEqual(new[at : at + 56], patcher.RESOURCES_SHADOW_NEW)
        both = patcher.resources_shadow_map_pef(patcher.resources_term_close_pef(old))
        self.assertEqual(hashlib.sha256(both).hexdigest()[:16], "5103af733b0e8674")   # = scratch prototype
        with self.assertRaises(ValueError):
            patcher.resources_shadow_map_pef(both)                                    # not re-applied


class PSMotherboardGossamerTests(unittest.TestCase):
    """G3 identity option B: DFM loads PSMotherboard for the Beige G3's own root "compatible" ("AAPL,Gossamer"),
    and PSMotherboard accepts it as box 4."""

    PSMB = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__Hardware_Support__PSMotherboard.pef"

    @staticmethod
    def _target(word: int, at: int) -> int:
        if word >> 26 == 18:                                   # b / bl
            disp = word & 0x03FFFFFC
            return at + (disp - 0x04000000 if disp & 0x02000000 else disp)
        disp = word & 0xFFFC                                   # bc
        return at + (disp - 0x10000 if disp & 0x8000 else disp)

    def test_refuses_unknown_psmotherboard(self) -> None:
        with self.assertRaises(ValueError):
            patcher.psmotherboard_gossamer_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_layout(self) -> None:
        stub = 0x77A8
        code = patcher._psmotherboard_gossamer_stub(stub)
        name = patcher.PSMOTHERBOARD_GOSSAMER_NAME
        self.assertEqual(code[8 : 8 + len(name)], name)                       # inline name after the bl
        words = {stub + i: struct.unpack(">I", code[i : i + 4])[0] for i in range(0, len(code), 4)}
        self.assertEqual(self._target(words[stub + 4], stub + 4), stub + 0x18)  # bl -> mflr r4 (LR = name)
        self.assertEqual(words[stub + 4] & 1, 1)
        self.assertEqual(words[stub + 0x18], 0x7C8802A6)                       # mflr r4
        self.assertEqual(self._target(words[stub + 0x2C], stub + 0x2C), stub + 0x44)   # bne done
        self.assertEqual(self._target(words[stub + 0x3C], stub + 0x3C), stub + 0x20)   # bne loop
        self.assertEqual(words[stub + 0x40], 0x38E00004)                       # li r7,4 on a match
        self.assertEqual(words[stub + 0x44], 0x38C20A38)                       # addi r6,r2,0xA38 (box)
        self.assertEqual(words[stub + 0x48], 0x90E60000)                       # stw r7,0(r6)
        last = stub + len(code) - 4
        self.assertEqual(self._target(words[last], last), patcher.PSMOTHERBOARD_RESUME)

    @unittest.skipUnless(PSMB.exists(), "PSMotherboard not extracted locally (Apple binary, not tracked)")
    def test_real_gossamer_psmotherboard(self) -> None:
        old = self.PSMB.read_bytes()
        new, stub = patcher.psmotherboard_gossamer_pef(old)
        code_off = struct.unpack(">I", old[60:64])[0]
        code_len = struct.unpack(">I", old[48:52])[0]
        self.assertEqual(stub, code_len)
        diff = [i for i in range(code_off + code_len) if old[i] != new[i]]
        at = code_off + patcher.PSMOTHERBOARD_BOX0_STORE
        self.assertTrue(all(at <= i < at + 4 or i < 40 + 28 * 3 for i in diff))   # branch word + headers only
        branch = struct.unpack(">I", new[at : at + 4])[0]
        self.assertEqual(self._target(branch, patcher.PSMOTHERBOARD_BOX0_STORE), stub)
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        a, b = pef_dump.section_image(old, 1), pef_dump.section_image(new, 1)
        self.assertEqual(len(a), len(b))
        slot = patcher.PSMOTHERBOARD_FAMILY_7300
        self.assertTrue(all(slot <= i < slot + 32 for i in range(len(a)) if a[i] != b[i]))   # one family entry
        self.assertEqual(b[slot : slot + 14], b"\x0dAAPL,Gossamer")
        self.assertEqual(pef_dump.section_image(new, 2), pef_dump.section_image(old, 2))      # loader intact
        with self.assertRaises(ValueError):
            patcher.psmotherboard_gossamer_pef(new)                                    # not re-applied


class WindowsDeadStackTests(unittest.TestCase):
    """FBB-11: Windows skips windows whose port lies in the [low, high) range 68kExceptionVectors sets at quit."""

    WINDOWS = REPO_ROOT / "build/ghidra/bin/Windows_golden_b3.pef"

    def test_refuses_unknown_windows(self) -> None:
        with self.assertRaises(ValueError):
            patcher.windows_dead_stack_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_shape(self) -> None:
        stub = 0x22174
        code = patcher._windows_dead_stub(stub, 0x81210038, (10, 9), 11, 0x0A44, 0x09FC, 0x8E90)
        w = struct.unpack(">12I", code)
        self.assertEqual(w[0], 0x81210038)                       # replaced word first
        self.assertEqual(w[1], 0x81490008)                       # lwz r10,8(r9): the port
        self.assertEqual((w[2], w[3]), (0x3D620001, 0x816B8E90))  # addis r11,r2,1; lwz r11,-0x7170(r11): low
        self.assertEqual((w[6], w[7]), (0x3D620001, 0x816B8E94))  # high
        self.assertEqual(w[4], 0x7C0A5840)                       # cmplw r10,r11
        target = lambda i: stub + 4 * i + ((w[i] & 0xFFFC) - (0x10000 if w[i] & 0x8000 else 0))  # noqa: E731
        self.assertEqual((w[5] >> 16, target(5)), (0x4180, stub + 0x2C))    # blt live
        self.assertEqual((w[9] >> 16, target(9)), (0x4080, stub + 0x2C))    # bge live
        b = lambda i: stub + 4 * i + ((w[i] & 0x03FFFFFC) - (0x04000000 if w[i] & 0x02000000 else 0))  # noqa: E731
        self.assertEqual(b(10), 0x0A44)                          # dead
        self.assertEqual(b(11), 0x09FC)                          # live

    @unittest.skipUnless(WINDOWS.exists(), "Windows not extracted locally (Apple binary, not tracked)")
    def test_real_windows(self) -> None:
        old = self.WINDOWS.read_bytes()
        new, slot, sites = patcher.windows_dead_stack_pef(old)
        self.assertEqual(slot - patcher.WINDOWS_TOC, patcher.WINDOWS_DEAD_RANGE_DISP)
        self.assertEqual(len(sites), len(patcher.WINDOWS_DEAD_SITES))
        code_off = struct.unpack(">I", old[60:64])[0]
        code_len = struct.unpack(">I", old[48:52])[0]
        changed = [i for i in range(code_off, code_off + code_len) if old[i] != new[i]]
        site_words = {code_off + s[1] + k for s in patcher.WINDOWS_DEAD_SITES for k in range(4)}
        self.assertTrue(set(changed) <= site_words)              # only the six branch words in old code
        nsec = struct.unpack(">H", new[32:34])[0]
        data_total = [struct.unpack(">I", new[40 + 28 * i + 8 : 40 + 28 * i + 12])[0] for i in range(nsec)
                      if new[40 + 28 * i + 24] in (1, 2)][0]
        self.assertEqual(data_total, slot + 8)
        with self.assertRaises(ValueError):
            patcher.windows_dead_stack_pef(new)                  # not re-applied


class PidataEncodeTests(unittest.TestCase):
    """pidata_encode round-trips through pef_dump.unpack_pidata, including long runs (multi-byte counts)."""

    def test_round_trip(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        for x in (b"", b"\x01", bytes(7), bytes(8), bytes(300) + b"ab" + bytes(5) + b"c" * 200,
                  bytes(range(256)) * 9 + bytes(20000)):
            self.assertEqual(pef_dump.unpack_pidata(patcher.pidata_encode(x), len(x)), x)


class GossamerShimLinesTests(unittest.TestCase):
    """The harness drops the shim's LEGACY-ROOT-7200 block for images with the G3 identity patch."""

    SHIM = REPO_ROOT / "tools/boot/gossamer_of20f1_powersurge_shim.fs"

    def test_legacy_block_kept_or_dropped(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tests/b2s_stress_env"))
        import copland_stress_env as env  # noqa: E402

        legacy = env.gossamer_shim_lines(self.SHIM, keep_legacy_root=True)
        native = env.gossamer_shim_lines(self.SHIM, keep_legacy_root=False)
        root = ['dev /', '" compatible" delete-property', '" AAPL,7200" encode-string " compatible" property']
        i = legacy.index(root[0])
        self.assertEqual(legacy[i : i + 3], root)
        self.assertEqual(legacy[:i] + legacy[i + 3 :], native)
        self.assertNotIn(root[2], native)
        self.assertEqual(native[-1], "go")


class DialogsClassicFocusTests(unittest.TestCase):
    """Classic dialog keyboard focus: IsKeyboardSelectableItem editText rule behind a per-process flag."""

    DIALOGS = REPO_ROOT / "build/ghidra/bin/System_Libraries__Dialogs.pef"

    def test_refuses_unknown_dialogs(self) -> None:
        with self.assertRaises(ValueError):
            patcher.dialogs_classic_focus_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_layout(self) -> None:
        stub = 0x11818
        words = struct.unpack(">24I", patcher._dialogs_keysel_stub(stub))
        self.assertEqual(words[0], 0x81820000 | patcher.DIALOGS_FOCUS_FLAG_DISP)    # library checks this word
        self.assertEqual(words[2], 0x80610038)                                      # replayed lwz r3,0x38(r1)

        def target(idx: int, bits: int) -> int:
            w = words[idx]
            mask = 0xFFFC if bits == 16 else 0x03FFFFFC
            disp = w & mask
            sign = 0x8000 if bits == 16 else 0x02000000
            disp -= 2 * sign if disp & sign else 0
            return stub + 4 * idx + disp

        self.assertEqual(target(3, 16), stub + 4 * 21)                              # flag clear -> original
        self.assertEqual(target(21, 26), patcher.DIALOGS_KEYSEL_SITE + 4)
        for idx in (18, 20):
            self.assertEqual(target(idx, 26), patcher.DIALOGS_KEYSEL_EPILOGUE)
        self.assertEqual((words[17], words[19]), (0x38600000, 0x38600001))

    def test_stub_rule(self) -> None:
        """Walk the stub's decision for each classic item type (flag set)."""
        words = struct.unpack(">24I", patcher._dialogs_keysel_stub(0))
        def decide(t: int) -> str:
            pc, cr = 4, 0
            while True:
                w = words[pc]
                if w >> 26 in (10, 11):                      # cmplwi / cmpwi r12,imm
                    imm = w & 0xFFFF
                    cr = (t > imm) - (t < imm)
                elif w >> 26 == 16:                          # bc
                    bo_bi = w & 0xFFFF0000
                    taken = {0x41820000: cr == 0, 0x40820000: cr != 0,
                             0x41810000: cr > 0, 0x40800000: cr >= 0}[bo_bi]
                    if taken:
                        pc += (w & 0xFFFC) // 4
                        continue
                elif w >> 26 == 18:                          # b
                    return "original" if pc == 12 or pc == 21 else "epilogue"
                elif w == 0x38600000:
                    return "no"
                elif w == 0x38600001:
                    return "yes"
                pc += 1
        for t, want in ((16, "yes"), (16 | 0x80, "yes"), (4, "no"), (5, "no"), (6, "no"), (7, "no"), (8, "no"),
                        (32, "no"), (64, "no"), (0, "original"), (1, "original"), (17, "original")):
            self.assertEqual(decide(t & 0x7F), want, t)

    @unittest.skipUnless(DIALOGS.exists(), "D11E4 Dialogs not extracted locally (Apple binary, not tracked)")
    def test_real_dialogs_site_redirected(self) -> None:
        old = self.DIALOGS.read_bytes()
        new, stub, slot = patcher.dialogs_classic_focus_pef(old)
        self.assertEqual((stub, slot), (0x11818, 0x33F4))
        self.assertEqual(len(new), len(old) + 96)
        code_off = struct.unpack(">I", new[60:64])[0]
        b = struct.unpack(">I", new[code_off + 0xA68 : code_off + 0xA6C])[0]
        self.assertEqual((b >> 26, b & 3, 0xA68 + (b & 0x03FFFFFC)), (18, 0, stub))


class DialogsFocusRefreshTests(unittest.TestCase):
    """Type-select fix: SetDialogKeyboardFocusItem always does Unset/Set (code +0x2DC beq -> nop)."""

    DIALOGS = REPO_ROOT / "build/ghidra/bin/System_Libraries__Dialogs.pef"

    def test_refuses_unexpected_bytes(self) -> None:
        with self.assertRaises(ValueError):
            patcher.dialogs_focus_refresh_pef(HIListsMenuProcGuardTests._synthetic_pef())

    @unittest.skipUnless(DIALOGS.exists(), "D11E4 Dialogs not extracted locally (Apple binary, not tracked)")
    def test_real_dialogs_one_word_changed(self) -> None:
        classic, _, _ = patcher.dialogs_classic_focus_pef(self.DIALOGS.read_bytes())
        new = patcher.dialogs_focus_refresh_pef(classic)
        code_off = struct.unpack(">I", new[60:64])[0]
        at = code_off + patcher.DIALOGS_SETFOCUS_SKIP
        self.assertEqual(struct.unpack(">I", new[at : at + 4])[0], 0x60000000)
        self.assertEqual(len(new), len(classic))
        self.assertEqual([i for i in range(0, len(new), 4) if new[i:i + 4] != classic[i:i + 4]], [at])
        with self.assertRaises(ValueError):          # not applicable twice
            patcher.dialogs_focus_refresh_pef(new)


class GestaltHardwareHookTests(unittest.TestCase):
    """D12: Gestalt InstallOrphanSelectors calls the weak GestaltHardware import first."""

    GESTALT = REPO_ROOT / "build/ghidra/bin/System_Libraries__Gestalt.pef"

    def test_refuses_unknown_gestalt(self) -> None:
        with self.assertRaises(ValueError):
            patcher.gestalt_hardware_hook_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_stub_layout(self) -> None:
        stub, disp = 0x2E6C, 0xF20
        words = struct.unpack(">24I", patcher._gestalt_orphan_stub(stub, disp))
        self.assertEqual(words[3], 0x81820000 | disp)                               # lwz r12,import(r2)
        self.assertEqual((words[5], 5 * 4 + 0x2C), (0x4182002C, 16 * 4))            # nil import -> done
        self.assertEqual((words[14], 14 * 4 + 8), (0x41820008, 16 * 4))             # nil result -> done
        self.assertEqual(words[7], 0x8062FFE4)                                      # D11E4 table pointer
        self.assertEqual(words[15], 0x9062FFE4)
        self.assertEqual(words[19], 0x7C0802A6)                                     # replayed mflr r0
        d = words[20] & 0x03FFFFFC
        d -= 0x04000000 if d & 0x02000000 else 0
        self.assertEqual(stub + 4 * 20 + d, patcher.GESTALT_INSTALL_ORPHANS + 4)

    @unittest.skipUnless(GESTALT.exists(), "D11E4 Gestalt not extracted locally (Apple binary, not tracked)")
    def test_loader_last_keeps_sections(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        old = self.GESTALT.read_bytes()
        moved = patcher.pef_loader_last(old)
        for sec in (0, 1):
            self.assertEqual(pef_dump.section_image(moved, sec), pef_dump.section_image(old, sec))
        self.assertEqual(pef_dump.parse_pef(moved)["exports"], pef_dump.parse_pef(old)["exports"])
        self.assertEqual(patcher.pef_loader_last(moved), moved)

    @unittest.skipUnless(GESTALT.exists(), "D11E4 Gestalt not extracted locally (Apple binary, not tracked)")
    def test_real_gestalt_weak_import_and_entry(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        new, stub, slot = patcher.gestalt_hardware_hook_pef(self.GESTALT.read_bytes())
        self.assertEqual((stub, slot), (0x2E6C, 0xFE0))
        lib = pef_dump.parse_pef(new)["libraries"][-1]
        self.assertEqual((lib["name"], lib["weak"], lib["symbols"]),
                         ("GestaltHardware", True, ["GestaltHardware_OrphanTable"]))
        code = pef_dump.section_image(new, 0)
        b = struct.unpack(">I", code[0x1CD8:0x1CDC])[0]
        self.assertEqual((b >> 26, b & 3, 0x1CD8 + (b & 0x03FFFFFC)), (18, 0, stub))


class BlockStorageServerRebuildTests(unittest.TestCase):
    """G3 (owner decisions 2026-12-06): the golden builder installs the D11E4-matching BSS rebuild."""

    APPLE_BSS = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__Hardware_Support__BlockStorageServer.pef"

    def test_canonical_pef_matches_constant(self) -> None:
        data = patcher.CANONICAL_BSS_PEF.read_bytes()
        self.assertEqual(patcher.hashlib.sha256(data).hexdigest(), patcher.CANONICAL_BSS_SHA256)
        self.assertEqual(data[:12], b"Joy!peffpwpc")

    def test_refuses_unknown_original(self) -> None:
        with self.assertRaises(ValueError):
            patcher.block_storage_server_replacement(b"Joy!peffpwpc" + bytes(64),
                                                     patcher.CANONICAL_BSS_PEF.read_bytes())

    @unittest.skipUnless(APPLE_BSS.exists(), "D11E4 BlockStorageServer not extracted locally (Apple binary, not tracked)")
    def test_real_original_replaced_and_non_pef_refused(self) -> None:
        old = self.APPLE_BSS.read_bytes()
        new = patcher.CANONICAL_BSS_PEF.read_bytes()
        self.assertEqual(patcher.block_storage_server_replacement(old, new), new)
        with self.assertRaises(ValueError):
            patcher.block_storage_server_replacement(old, b"\x00" * len(new))


def _branch_target(word: int, here: int) -> int:
    """Target of an I-form (b/bl) or B-form (bc) branch at `here`."""
    if word >> 26 == 18:
        d = word & 0x03FFFFFC
        d -= 0x04000000 if d & 0x02000000 else 0
    else:
        d = word & 0xFFFC
        d -= 0x10000 if d & 0x8000 else 0
    return here + d


class MenusMdef0MenuProcTests(unittest.TestCase):
    """FBB-5: GetMenu and NewMenu give standard menus the MDEF 0 menuProc (InstallMenuDefinitions)."""

    MENUS = REPO_ROOT / "build/ghidra/bin/System_Libraries__MenusBundle_Menus.pef"

    def test_refuses_unknown_menus(self) -> None:
        with self.assertRaises(ValueError):
            patcher.menus_mdef0_menuproc_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_newmenu_stub_layout(self) -> None:
        stub = 0x189B0
        words = struct.unpack(">16I", patcher._menus_newmenu_stub(stub))
        self.assertEqual(words[3], 0x80610078)                                      # menu: caller's 0x38(r1)
        self.assertEqual((words[4], words[5]), (0x3C804D44, 0x60844546))            # 'MDEF'
        self.assertEqual((words[6], words[7]), (0x38A00000, 0x38C00000))            # id 0, 0
        self.assertEqual((words[8] & 3, _branch_target(words[8], stub + 32)),
                         (1, patcher.MENUS_INSTALL_MENU_DEFINITIONS))
        self.assertEqual(words[9], 0x80610078)                                      # r3 = menu on return
        self.assertEqual(words[13], 0x4E800020)

    @unittest.skipUnless(MENUS.exists(), "D11E4 Menus not extracted locally (Apple binary, not tracked)")
    def test_real_menus_sites(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        old = self.MENUS.read_bytes()
        new, stub = patcher.menus_mdef0_menuproc_pef(old)
        self.assertEqual(len(new), len(old) + 64)
        code = pef_dump.section_image(new, 0)
        self.assertEqual(stub, len(pef_dump.section_image(old, 0)))
        g = struct.unpack(">I", code[0x13208:0x1320C])[0]
        self.assertEqual((g & 0xFFFF0000, _branch_target(g, 0x13208)), (0x41820000, 0x132A4))
        n = struct.unpack(">I", code[0x12FC4:0x12FC8])[0]
        self.assertEqual((n >> 26, n & 3, _branch_target(n, 0x12FC4)), (18, 1, stub))
        self.assertEqual(code[0x12FC8:0x12FD8], pef_dump.section_image(old, 0)[0x12FC8:0x12FD8])


class MemoryHandleCheckTests(unittest.TestCase):
    """FBB-5: the 12 handle calls check for a real master pointer of a real heap before GetHandleHeap."""

    MEMORY = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__Memory.pef"
    BASE = 0x16BA4
    ZONE = 0x00100000            # synthetic zone header; blocks at [ZONE+0x1000, ZONE+0x10000)

    def _run(self, h: int, mem: dict[int, int], in_zone: bool = True, tree: int | None = None,
             lm_appl: int = 0, mapped=lambda a: True) -> str:
        """Interpret the checked lookup over a word-addressed memory model. Returns 'real' (tail call to
        GetHandleHeap with r3..r5 restored) or 'fake' (returns MEMORY_NOT_A_HANDLE)."""
        code = patcher._memory_checked_lookup(self.BASE, 0x5F68)
        words = struct.unpack(f">{len(code) // 4}I", code)
        helpers = {v: k for k, v in patcher.MEMORY_HELPERS.items()}
        r = [0] * 32
        r[1], r[3], r[4], r[5] = 0x8000, h, 0x7000, 0x7004
        stack: dict[int, int] = {}
        def ld(a: int) -> int: return stack.get(a, mem.get(a, 0))
        cr = 0
        pc = self.BASE
        for _ in range(500):
            w = words[(pc - self.BASE) // 4]
            op, rd, ra, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
            simm = imm - 0x10000 if imm & 0x8000 else imm
            nxt = pc + 4
            if w in (0x7C0802A6, 0x7C0803A6, 0x60000000):
                pass                                                   # mflr / mtlr / nop
            elif op == 36:                                             # stw
                stack[(r[ra] + simm) & 0xFFFFFFFF] = r[rd]
            elif op == 37:                                             # stwu
                r[ra] = (r[ra] + simm) & 0xFFFFFFFF
                stack[r[ra]] = r[rd]
            elif op == 32:                                             # lwz
                r[rd] = ld((r[ra] + simm) & 0xFFFFFFFF)
            elif op == 34:                                             # lbz (heap type byte: model keeps bytes in words)
                r[rd] = ld((r[ra] + simm) & 0xFFFFFFFF) & 0xFF
            elif op == 15:                                             # addis / lis
                r[rd] = ((r[ra] if ra else 0) + (simm << 16)) & 0xFFFFFFFF
            elif op == 14:                                             # addi / li
                r[rd] = ((r[ra] if ra else 0) + simm) & 0xFFFFFFFF
            elif op == 11:                                             # cmpwi
                a = r[ra] - (1 << 32) if r[ra] & 0x80000000 else r[ra]
                cr = (a > simm) - (a < simm)
            elif op == 28:                                             # andi.
                r[ra] = r[rd] & imm
                cr = 1 if r[ra] else 0
            elif op == 31 and (w >> 1) & 0x3FF == 32:                  # cmplw
                a, b = r[ra], r[(w >> 11) & 31]
                cr = (a > b) - (a < b)
            elif op == 31 and (w >> 1) & 0x3FF == 444:                 # mr (or)
                r[ra] = r[rd]
            elif op == 31 and (w >> 1) & 0x3FF == 40:                  # subf
                r[rd] = (r[(w >> 11) & 31] - r[ra]) & 0xFFFFFFFF
            elif op == 16:                                             # bc
                taken = {0x4182: cr == 0, 0x4082: cr != 0, 0x4180: cr < 0, 0x4080: cr >= 0}[w >> 16]
                if taken:
                    nxt = _branch_target(w, pc)
            elif op == 18 and w & 1 and self.BASE <= _branch_target(w, pc) < self.BASE + len(code):
                r[3] = 0 if mapped(r[4]) else 0xFFFFFFFF                # GetAreaFromAddress via the TOC slot
            elif op == 18 and w & 1:                                   # bl helper
                name = helpers[_branch_target(w, pc)]
                if name == "LMGetApplZone":
                    r[3] = lm_appl
                elif name in ("LMGetSysZone", "CurrentAddressSpaceID"):
                    r[3] = 0
                elif name.startswith("IsAddressIn"):
                    r[3] = int(in_zone and name == "IsAddressInAppZone")
                elif name == "GetApplicationZone" or name == "GetTheZone":
                    r[3] = self.ZONE
                elif name == "FindInHeapTree":
                    r[3] = self.ZONE if tree is None else tree
                else:
                    raise AssertionError(name)
            elif op == 18 and self.BASE <= _branch_target(w, pc) < self.BASE + len(code):
                nxt = _branch_target(w, pc)                            # b inside the lookup
            elif op == 18:                                             # b out: only the tail call
                self.assertEqual(_branch_target(w, pc), patcher.MEMORY_GET_HANDLE_HEAP)
                self.assertEqual((r[1], r[3], r[4], r[5]), (0x8000, h, 0x7000, 0x7004))
                return "real"
            elif w == 0x4E800020:
                self.assertEqual((r[1], r[3]), (0x8000, patcher.MEMORY_NOT_A_HANDLE))
                self.assertEqual((stack[0x7000], stack[0x7004]), (self.ZONE, 0))
                return "fake"
            else:
                raise AssertionError(f"unmodelled instruction {w:08x} at {pc:#x}")
            pc = nxt
        raise AssertionError("no exit")

    def _heap(self, extra: dict[int, int] | None = None, htype: int = 3) -> dict[int, int]:
        z = self.ZONE
        mem = {z + 0x18: z + 0x1000, z + 0x40: z + 0x10000, z + 0x1E: htype}
        mem.update(extra or {})
        return mem

    def test_refuses_unknown_memory(self) -> None:
        with self.assertRaises(ValueError):
            patcher.memory_handle_check_pef(HIListsMenuProcGuardTests._synthetic_pef())

    def test_real_master_pointer(self) -> None:
        h, p = self.ZONE + 0x1100, self.ZONE + 0x2010
        self.assertEqual(self._run(h, self._heap({h: p, p - 4: h - self.ZONE})), "real")

    def test_empty_handle_left_to_get_handle_heap(self) -> None:
        self.assertEqual(self._run(self.ZONE + 0x1100, self._heap({self.ZONE + 0x1100: 0})), "real")

    def test_handle_outside_every_zone(self) -> None:
        self.assertEqual(self._run(0x76001234, {0x76001234: self.ZONE + 0x2010}, in_zone=False), "fake")

    def test_not_in_heap_tree(self) -> None:
        h = self.ZONE + 0x1100
        self.assertEqual(self._run(h, self._heap({h: self.ZONE + 0x2010}), tree=0), "fake")

    def test_pointer_outside_heap(self) -> None:          # HyperCard: global -> routine descriptor elsewhere
        h = self.ZONE + 0x1100
        self.assertEqual(self._run(h, self._heap({h: 0x76002E10})), "fake")

    def test_not_its_master_pointer(self) -> None:
        h, p = self.ZONE + 0x1100, self.ZONE + 0x2010
        self.assertEqual(self._run(h, self._heap({h: p, p - 4: 0x12345678})), "fake")

    def test_wrong_heap_type(self) -> None:
        h, p = self.ZONE + 0x1100, self.ZONE + 0x2010
        self.assertEqual(self._run(h, self._heap({h: p, p - 4: h - self.ZONE}, htype=0)), "fake")

    def test_master_pointer_of_inner_heap(self) -> None:
        sub = self.ZONE + 0x4000
        h, p = sub + 0x200, sub + 0x1010
        mem = self._heap({sub + 0x18: sub + 0x100, sub + 0x40: sub + 0x2000, sub + 0x1E: 7, h: p, p - 4: h - sub})
        self.assertEqual(self._run(h, mem), "real")

    def test_classic_appl_zone(self) -> None:          # classic partition heap: low-memory ApplZone
        h, p = self.ZONE + 0x1100, self.ZONE + 0x2010
        self.assertEqual(self._run(h, self._heap({h: p, p - 4: h - self.ZONE}), in_zone=False,
                                   lm_appl=self.ZONE), "real")

    def _shared(self, off: int = 0) -> tuple[int, int, dict[int, int]]:
        heap = 0x03200000                                 # a heap outside every zone (shared Toolbox heap)
        h, p = heap + 0x40A0, heap + 0xF420
        mem = {heap + 0x18: heap + 0x100, heap + 0x40: heap + 0x20000, heap + 0x1E: 7, h: p, p - 4: h - heap + off}
        return h, p, mem

    def test_shared_heap_handle(self) -> None:           # the PackRgn region handle
        h, _, mem = self._shared()
        self.assertEqual(self._run(h, mem, in_zone=False), "real")

    def test_shared_heap_wrong_offset(self) -> None:
        h, _, mem = self._shared(off=0x40)
        self.assertEqual(self._run(h, mem, in_zone=False), "fake")

    def test_outside_heap_header_unmapped(self) -> None:  # HyperCard: never read an unmapped heap header
        h, _, mem = self._shared()
        self.assertEqual(self._run(h, mem, in_zone=False, mapped=lambda a: not 0x03200000 <= a < 0x03201000), "fake")

    def test_outside_master_pointer_unmapped(self) -> None:
        h, p, mem = self._shared()
        self.assertEqual(self._run(h, mem, in_zone=False, mapped=lambda a: a != p - 4), "fake")

    def test_outside_routine_descriptor(self) -> None:    # fake handle: *h = a routine descriptor, not a block
        h, p = 0x03FAA758, 0x03E0BB00
        self.assertEqual(self._run(h, {h: p, p - 4: 0x00000010, p: 0xAAFE0000}, in_zone=False), "fake")

    def test_site_stub(self) -> None:
        site, err, exit_to = patcher.MEMORY_GHH_SITES["c_HGetState"]
        stub = 0x16E24
        words = struct.unpack(">8I", patcher._memory_site_stub(stub, site, err, exit_to))
        self.assertEqual(words[0], 0x2C030000 | patcher.MEMORY_NOT_A_HANDLE)
        self.assertEqual(_branch_target(words[1], stub + 4), stub + 16)
        self.assertEqual((words[2], words[5]), (0xB061003A, 0xB061003A))          # sth r3,0x3a(r1)
        self.assertEqual(_branch_target(words[3], stub + 12), site + 12)
        self.assertEqual(words[4], 0x38600000)                                     # noErr
        self.assertEqual(_branch_target(words[6], stub + 24), exit_to)

    @unittest.skipUnless(MEMORY.exists(), "D11E4 Memory not extracted locally (Apple binary, not tracked)")
    def test_real_memory_sites(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        old = self.MEMORY.read_bytes()
        new, lookup = patcher.memory_handle_check_pef(old)
        self.assertEqual(lookup, self.BASE)
        code = pef_dump.section_image(new, 0)
        body = len(patcher._memory_checked_lookup(lookup, 0))
        for k, (site, err, exit_to) in enumerate(patcher.MEMORY_GHH_SITES.values()):
            bl, nop, b = struct.unpack(">III", code[site : site + 12])
            self.assertEqual((bl & 3, _branch_target(bl, site), nop), (1, lookup, 0x60000000))
            self.assertEqual((b & 3, _branch_target(b, site + 8)), (0, lookup + body + 32 * k))
        d_old, d_new = pef_dump.section_image(old, 1), pef_dump.section_image(new, 1)
        self.assertEqual((d_new[: len(d_old)], len(d_new)), (d_old, len(d_old) + 4))       # + the import's TOC slot
        lib = pef_dump.parse_pef(new)["libraries"][-1]
        self.assertEqual((lib["name"], lib["symbols"]), ("Kernel", ["GetAreaFromAddress"]))
        self.assertEqual(pef_dump.parse_pef(new)["exports"], pef_dump.parse_pef(old)["exports"])


class QuickDrawGlobalsGuardTests(unittest.TestCase):
    """FBB-6: _eGetQDGlobals returns the usual globals for a usable A5 world and private, valid globals
    (arrow cursor, empty port) when A5 is odd or the world is unmapped."""

    QUICKDRAW = REPO_ROOT / "build/ghidra/bin/Mac_OS_Folder__System_Libraries__Quickdraw.pef"   # D11E4 + F-01
    BASE = 0x687AC
    TOC = 0x20000
    CACHE, BLOCK, SPACE, AREA = 0x5370, 0x5378, 0x5368, 0x536C       # TOC displacements used by the model

    def _code(self) -> bytes:
        return patcher._quickdraw_gqg_guard(self.BASE, self.CACHE, self.BLOCK, self.SPACE, self.AREA)

    def _run(self, a5: int, mapped, mem: bytearray | None = None, words: dict | None = None):
        """Interpret the guard from its entry with r3 = A5. Returns (r3 at the epilogue, memory, kernel calls)."""
        code = self._code()
        ins = struct.unpack(f">{len(code) // 4}I", code)
        glue = {self.BASE + len(code) - 48: "space", self.BASE + len(code) - 24: "area"}
        m = mem if mem is not None else bytearray(1 << 20)
        addr = self._addr

        def ld(a: int, n: int) -> int:
            return int.from_bytes(m[addr(a) : addr(a) + n], "big")

        def st(a: int, n: int, v: int) -> None:
            m[addr(a) : addr(a) + n] = (v & ((1 << 8 * n) - 1)).to_bytes(n, "big")

        for a, v in (words or {}).items():
            st(a, 4, v)
        r = [0] * 32
        r[1], r[2], r[3] = 0x80000, self.TOC, a5
        calls: list[int] = []
        cr = 0
        pc = self.BASE
        for _ in range(2000):
            if pc == patcher.QUICKDRAW_GQG_EPILOGUE:
                self.assertEqual((r[1], r[2]), (0x80000, self.TOC))
                return r[3], m, calls
            w = ins[(pc - self.BASE) // 4]
            op, rd, ra, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
            simm = imm - 0x10000 if imm & 0x8000 else imm
            ea = (r[ra] + simm) & 0xFFFFFFFF
            nxt = pc + 4
            if w in (0x7C0802A6, 0x7C0803A6):
                pass
            elif op == 32:
                r[rd] = ld(ea, 4)
            elif op == 36:
                st(ea, 4, r[rd])
            elif op == 37:
                r[ra] = ea
                st(ea, 4, r[rd])
            elif op == 44:
                st(ea, 2, r[rd])
            elif op == 14:
                r[rd] = ((r[ra] if ra else 0) + simm) & 0xFFFFFFFF
            elif op == 28:                                       # andi.
                r[ra] = r[rd] & imm
                cr = 0 if r[ra] == 0 else 1
            elif op == 21 and w == 0x5400843E:                   # srwi r0,r0,16
                r[0] = r[0] >> 16
            elif op == 11:
                a = r[ra] - (1 << 32) if r[ra] & 0x80000000 else r[ra]
                cr = (a > simm) - (a < simm)
            elif op == 31 and (w >> 1) & 0x3FF == 32:            # cmplw
                a, b = r[ra], r[(w >> 11) & 31]
                cr = (a > b) - (a < b)
            elif op == 31 and (w >> 1) & 0x3FF == 444:           # mr
                r[ra] = r[rd]
            elif w == 0x4E800020:                                # blr (from the mapped helper)
                nxt = r[0]
            elif op == 16:
                if {0x4182: cr == 0, 0x4082: cr != 0}[w >> 16]:
                    nxt = _branch_target(w, pc)
            elif op == 18 and w & 1 and _branch_target(w, pc) in glue:
                if glue[_branch_target(w, pc)] == "space":
                    r[3] = 0x77
                else:
                    self.assertEqual((r[3], r[5] - r[1]), (0x77, 0x40))
                    calls.append(r[4])
                    r[3] = 0 if mapped(r[4]) else 0xFFFFFFFF
                st(r[1] + 0x14, 4, self.TOC)                     # the glue saves the TOC
            elif op == 18:
                if w & 1:
                    st(r[1] + 8, 4, nxt)                         # model: the helper's mflr/stw saves this
                    r[0] = nxt
                nxt = _branch_target(w, pc)
            else:
                raise AssertionError(f"unmodelled instruction {w:08x} at {pc:#x}")
            if w == 0x80010008:                                  # lwz r0,8(r1) in the helper's epilogue
                r[0] = ld(r[1] + 8, 4)
            pc = nxt
        raise AssertionError("no exit")

    @staticmethod
    def _addr(a: int) -> int:
        """Memory model: 1 MB; addresses below 0xF0000 as is, higher ones folded into 0xF0000..0xFFFFF."""
        a &= 0xFFFFFFFF
        return a if a < 0xF0000 else 0xF0000 + (a & 0xFFFF)

    def _ld(self, mem: bytearray, a: int, n: int) -> int:
        return int.from_bytes(mem[self._addr(a) : self._addr(a) + n], "big")

    A5, P = 0x041DB392, 0x041DA348          # TattleTech's usable A5 world (CurrentA5, *(CurrentA5) on c31)

    def test_usable_world(self) -> None:
        res, mem, calls = self._run(self.A5, lambda a: True, words={self.A5: self.P})
        self.assertEqual(res, self.P - 0xCA)
        self.assertEqual(calls, [self.A5, self.A5 + 3, self.P - 0xCA, self.P + 3])
        cache = self.TOC + self.CACHE
        self.assertEqual((self._ld(mem, cache, 4), self._ld(mem, cache + 4, 4)), (self.A5, self.P))

    def test_cached_world_skips_the_kernel(self) -> None:
        res, _, calls = self._run(self.A5, lambda a: False, words={self.A5: self.P, self.TOC + self.CACHE: self.A5,
                                                                    self.TOC + self.CACHE + 4: self.P})
        self.assertEqual((res, calls), (self.P - 0xCA, []))

    def test_cache_is_rechecked_when_the_world_changes(self) -> None:
        res, _, calls = self._run(self.A5, lambda a: True, words={self.A5: self.P + 8, self.TOC + self.CACHE: self.A5,
                                                                   self.TOC + self.CACHE + 4: self.P})
        self.assertEqual((res, len(calls)), (self.P + 8 - 0xCA, 4))

    def _private(self, mem: bytearray, off: int, n: int) -> int:
        return self._ld(mem, self.TOC + self.BLOCK + off, n)

    def test_odd_a5_gets_private_globals(self) -> None:      # TattleTech quit: A5 = CurrentA5 + 1
        res, mem, calls = self._run(self.A5 + 1, lambda a: True)
        block = self.TOC + self.BLOCK
        self.assertEqual((res, calls), (block, []))
        self.assertEqual(self._private(mem, 0xCA, 4), block + patcher.QD_PRIVATE_PORT)       # thePort
        self.assertEqual(self._private(mem, 0x4C, 4), 1)                                       # randSeed
        arrow = struct.unpack(">34H", (b"".join(self._private(mem, 0x5E + 2 * k, 2).to_bytes(2, "big")
                                                for k in range(34))))
        self.assertEqual(arrow, patcher.QD_ARROW_CURSOR)
        master = block + patcher.QD_PRIVATE_MASTER
        self.assertEqual(self._private(mem, patcher.QD_PRIVATE_PORT + 24, 4), master)          # visRgn
        self.assertEqual(self._private(mem, patcher.QD_PRIVATE_PORT + 28, 4), master)          # clipRgn
        self.assertEqual(self._private(mem, patcher.QD_PRIVATE_MASTER, 4), block + patcher.QD_PRIVATE_RGN)
        self.assertEqual([self._private(mem, patcher.QD_PRIVATE_RGN + 2 * k, 2) for k in range(5)], [10, 0, 0, 0, 0])

    def test_unmapped_globals_get_private_globals(self) -> None:   # *(A5) = 0xA21DB348 (garbage A5 world)
        res, _, calls = self._run(self.A5, lambda a: a in (self.A5, self.A5 + 3), words={self.A5: 0xA21DB348})
        self.assertEqual((res, calls), (self.TOC + self.BLOCK, [self.A5, self.A5 + 3, 0xA21DB348 - 0xCA]))

    def test_private_globals_are_initialized_once(self) -> None:
        _, mem, _ = self._run(self.A5 + 1, lambda a: True)
        a = self._addr(self.TOC + self.BLOCK + 0xCA)
        mem[a : a + 4] = (0x12345678).to_bytes(4, "big")       # e.g. SetPort during teardown
        res, mem, _ = self._run(self.A5 + 1, lambda a: True, mem=mem)
        self.assertEqual((res, self._private(mem, 0xCA, 4)), (self.TOC + self.BLOCK, 0x12345678))

    def test_refuses_unknown_quickdraw(self) -> None:
        with self.assertRaises(ValueError):
            patcher.quickdraw_gqg_guard_pef(HIListsMenuProcGuardTests._synthetic_pef())

    @unittest.skipUnless(QUICKDRAW.exists(), "D11E4 QuickDraw not extracted locally (Apple binary, not tracked)")
    def test_real_quickdraw(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        old = bytearray(self.QUICKDRAW.read_bytes())
        if old.count(F24Q_BEFORE) != 1:
            self.skipTest("local QuickDraw is not the D11E4 + F-01 build")
        i = old.index(F24Q_BEFORE)
        old[i : i + len(F24Q_AFTER)] = F24Q_AFTER
        old = bytes(old)
        new, guard, cache, block = patcher.quickdraw_gqg_guard_pef(old)
        c_old, c_new = pef_dump.section_image(old, 0), pef_dump.section_image(new, 0)
        self.assertEqual(guard, len(c_old))
        changed = [k for k in range(0, len(c_old), 4) if c_old[k : k + 4] != c_new[k : k + 4]]
        self.assertEqual(changed, [patcher.QUICKDRAW_GQG_SITE])
        b = struct.unpack(">I", c_new[patcher.QUICKDRAW_GQG_SITE :][:4])[0]
        self.assertEqual((b & 3, _branch_target(b, patcher.QUICKDRAW_GQG_SITE)), (0, guard))
        d_old, d_new = pef_dump.section_image(old, 1), pef_dump.section_image(new, 1)
        self.assertEqual(d_new[: len(d_old)], d_old)
        self.assertEqual((cache, block, len(d_new)), (len(d_old) + 8, len(d_old) + 16,
                                                      len(d_old) + 16 + patcher.QD_PRIVATE_SIZE))
        self.assertEqual(block % 4, 0)
        libs = pef_dump.parse_pef(new)["libraries"]
        self.assertEqual([(lib["name"], lib["symbols"]) for lib in libs[-2:]],
                         [("Kernel", ["CurrentAddressSpaceID"]), ("Kernel", ["GetAreaFromAddress"])])
        self.assertEqual(pef_dump.parse_pef(new)["exports"], pef_dump.parse_pef(old)["exports"])




class NavigationDefaultLocationTests(unittest.TestCase):
    """D8 completion: Navigation's GetDefaultLocation returns the folder named by SFSaveDisk/CurDirStore
    (validated with FSMakeFSSpec) and the Desktop when they are unset or invalid."""

    NAVIGATION = REPO_ROOT / "build/ghidra/bin/System_Libraries__Navigation.pef"
    BASE = 0x60CB0

    def _run(self, save_disk: int, cur_dir: int, fsmake_err: int = 0, aecreate_err: int = 0):
        """Interpret the body with mocked glue. Returns the list of (call, args) it made."""
        code = patcher._navigation_default_location(self.BASE)
        ins = struct.unpack(f">{len(code) // 4}I", code)
        g = patcher.NAV_GLUE
        m = bytearray(0x10000)
        r = [0] * 32
        r[1], r[2], r[5] = 0x8000, 0x4000, 0x7000          # stack, TOC, result AEDesc *
        lr, ctr_ret, cr = 0xDEAD0, None, 0
        calls: list[tuple] = []

        def ld(a, n):
            return int.from_bytes(m[a : a + n], "big")

        def st(a, n, v):
            m[a : a + n] = (v & ((1 << 8 * n) - 1)).to_bytes(n, "big")

        def s32(v):
            v &= 0xFFFFFFFF
            return v - (1 << 32) if v & 0x80000000 else v

        pc = self.BASE
        for _ in range(500):
            if pc == 0xDEAD0:
                self.assertEqual((r[1], r[2]), (0x8000, 0x4000))
                return calls
            w = ins[(pc - self.BASE) // 4]
            op, rd, ra, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
            simm = imm - 0x10000 if imm & 0x8000 else imm
            ea = ((r[ra] if ra else 0) + simm) & 0xFFFFFFFF
            nxt = pc + 4
            if w == 0x7C0802A6:
                r[0] = lr
            elif w == 0x7C0803A6:
                lr = r[0]
            elif w == 0x4E800020:
                nxt = lr
            elif op == 32:
                r[rd] = ld(ea, 4)
            elif op == 36:
                st(ea, 4, r[rd])
            elif op == 37:
                st(ea, 4, r[rd]); r[ra] = ea
            elif op == 44:
                st(ea, 2, r[rd])
            elif op == 38:
                st(ea, 1, r[rd])
            elif op == 42:
                v = ld(ea, 2); r[rd] = v - 0x10000 if v & 0x8000 else v
            elif op == 14:
                r[rd] = ((r[ra] if ra else 0) + simm) & 0xFFFFFFFF
            elif op == 15:
                r[rd] = ((r[ra] if ra else 0) + (simm << 16)) & 0xFFFFFFFF
            elif op == 24:
                r[ra] = r[rd] | imm
            elif op == 11:
                a, b = s32(r[ra]), simm
                cr = 0 if a == b else (-1 if a < b else 1)
            elif op == 31 and (w >> 1) & 0x3FF == 444:        # or / or.  (mr / mr.)
                r[ra] = r[rd] | r[(w >> 11) & 31]
                if w & 1:
                    cr = 0 if r[ra] == 0 else (-1 if s32(r[ra]) < 0 else 1)
            elif op == 31 and (w >> 1) & 0x3FF == 922:        # extsh
                v = r[rd] & 0xFFFF; r[ra] = (v - 0x10000 if v & 0x8000 else v) & 0xFFFFFFFF
            elif op == 31 and (w >> 1) & 0x1FF == 104:        # neg
                r[rd] = (-s32(r[ra])) & 0xFFFFFFFF
            elif op == 16:
                bd = w & 0xFFFC
                bd = bd - 0x10000 if bd & 0x8000 else bd
                take = {0x4182: cr == 0, 0x4082: cr != 0, 0x4080: cr >= 0}[w >> 16]
                if take:
                    nxt = pc + bd
            elif op == 18:
                li = w & 0x03FFFFFC
                to = pc + (li - 0x04000000 if li & 0x02000000 else li)
                if w & 1:
                    name = {v: k for k, v in g.items()}.get(to) or {patcher.NAV_DESKTOP_CTOR: "DesktopCtor",
                                                                   patcher.NAV_DESKTOP_MAKEDESC: "DesktopMakeAEDesc"}[to]
                    args = tuple(s32(x) for x in r[3:7])
                    calls.append((name, args))
                    if name.startswith("LM") or name in ("FSMakeFSSpec", "AECreateDesc"):
                        st(r[1] + 20, 4, r[2]); r[2] = 0x9999        # glue: callee TOC
                    r[3] = {"LMGetSFSaveDisk": save_disk, "LMGetCurDirStore": cur_dir,
                            "FSMakeFSSpec": fsmake_err & 0xFFFFFFFF,
                            "AECreateDesc": aecreate_err & 0xFFFFFFFF}.get(name, r[3])
                else:
                    nxt = to
            elif w == 0x60000000:
                pass
            else:
                self.fail(f"unmodelled instruction {w:08x} at {pc:#x}")
            pc = nxt
        self.fail("did not return")

    def test_folder_from_globals(self):
        calls = self._run(save_disk=1, cur_dir=0x3EC)
        names = [c[0] for c in calls]
        self.assertEqual(names, ["LMGetSFSaveDisk", "LMGetCurDirStore", "FSMakeFSSpec", "AECreateDesc"])
        vref, dirid, name_ptr, spec = calls[2][1]
        self.assertEqual((vref, dirid), (-1, 0x3EC))
        self.assertEqual(calls[3][1], (0x66737320, spec, 70, 0x7000))

    def test_unset_cur_dir_gives_desktop(self):
        names = [c[0] for c in self._run(save_disk=1, cur_dir=0)]
        self.assertEqual(names, ["LMGetSFSaveDisk", "LMGetCurDirStore", "DesktopCtor", "DesktopMakeAEDesc"])

    def test_unset_save_disk_gives_desktop(self):
        names = [c[0] for c in self._run(save_disk=0, cur_dir=0x3EC)]
        self.assertEqual(names[-2:], ["DesktopCtor", "DesktopMakeAEDesc"])
        self.assertNotIn("FSMakeFSSpec", names)

    def test_invalid_folder_gives_desktop(self):
        calls = self._run(save_disk=1, cur_dir=0x3EC, fsmake_err=-43)
        self.assertEqual([c[0] for c in calls][-2:], ["DesktopCtor", "DesktopMakeAEDesc"])
        self.assertEqual(calls[-1][1][1], 0x7000)            # the caller's result descriptor

    def test_aecreatedesc_failure_gives_desktop(self):
        names = [c[0] for c in self._run(save_disk=1, cur_dir=0x3EC, aecreate_err=-108)]
        self.assertEqual(names[-2:], ["DesktopCtor", "DesktopMakeAEDesc"])

    def test_refuses_unknown_navigation(self):
        with self.assertRaises(ValueError):
            patcher.navigation_default_location_pef(b"Joy!peffpwpc" + bytes(200))

    @unittest.skipUnless(NAVIGATION.exists(), "D11E4 Navigation not extracted (local only)")
    def test_real_navigation(self):
        old = self.NAVIGATION.read_bytes()
        new, at = patcher.navigation_default_location_pef(old)
        self.assertEqual(at, self.BASE)
        code_off = struct.unpack(">I", new[60:64])[0]
        self.assertEqual(struct.unpack(">I", new[code_off + patcher.NAV_GETDEFLOC : code_off + patcher.NAV_GETDEFLOC + 4])[0],
                         patcher._ppc_branch(patcher.NAV_GETDEFLOC, at, False))
        self.assertEqual(new[code_off + at : code_off + at + 0xC0], patcher._navigation_default_location(at))
        self.assertEqual(len(new) - len(old), len(patcher._navigation_default_location(at)))


class NavigationPutNameSelectTests(unittest.TestCase):
    """Save dialogs: after PutFileDialog::InitDialog sets the default name, the whole name is selected."""

    NAVIGATION = REPO_ROOT / "build/ghidra/bin/System_Libraries__Navigation.pef"

    def test_stub_calls_setter_then_selects(self):
        base = 0x60D70
        words = struct.unpack(">17I", patcher._navigation_putname_select(base))
        self.assertEqual(words[0], 0x90410014)                       # saves r2 for the caller's reload
        calls = [(base + 4 * i, w) for i, w in enumerate(words) if w >> 26 == 18 and w & 1]
        self.assertEqual([patcher._ppc_branch(a, t, True) for a, t in
                          ((calls[0][0], patcher.NAV_PTR_GLUE), (calls[1][0], patcher.NAV_SELECT_ITEM_TEXT))],
                         [calls[0][1], calls[1][1]])
        self.assertIn(0x38C07FFF, words)                             # end = 32767
        self.assertEqual(words[-1], 0x4E800020)

    def test_refuses_unknown_navigation(self):
        with self.assertRaises(ValueError):
            patcher.navigation_putname_select_pef(b"Joy!peffpwpc" + bytes(200))

    @unittest.skipUnless(NAVIGATION.exists(), "D11E4 Navigation not extracted (local only)")
    def test_real_navigation_after_d8(self):
        d8, _ = patcher.navigation_default_location_pef(self.NAVIGATION.read_bytes())
        new, at = patcher.navigation_putname_select_pef(d8)
        code_off = struct.unpack(">I", new[60:64])[0]
        site = code_off + patcher.NAV_PUTNAME_CALL
        self.assertEqual(struct.unpack(">I", new[site : site + 4])[0],
                         patcher._ppc_branch(patcher.NAV_PUTNAME_CALL, at, True))
        self.assertEqual(new[code_off + at : code_off + at + 68], patcher._navigation_putname_select(at))


class EarlyKernelPoolTests(unittest.TestCase):
    """F-28: the kernel-resident pool's static early buffers (MemAllocatorGlobals) and the matching sizes in
    MemAllocators _eMemAllocatorsInitializeEarly are resized together, from any current layout."""

    def _b2s_image(self) -> bytearray:
        img = bytearray(_build_synthetic_copland_disk(_make_synthetic_mem_allocators(real_sites=True)))
        patcher.apply_b2s_patches(img)
        return img

    @staticmethod
    def _forks(img: bytearray) -> tuple[bytes, bytes]:
        vol = patcher.parse_hfs_volume(img)
        _, files = patcher._parse_catalog_raw(patcher.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
        out = []
        for path in (patcher.MAG_PATH, patcher.MA_PATH):
            e = next(f for f in files if f.path.endswith(path.split(":")[-1]))
            out.append(bytes(patcher.read_fork(img, vol, e.d_exts, e.d_lg_len)))
        return out[0], out[1]

    @staticmethod
    def _ma_word(ma: bytes, site: int) -> int:
        code = struct.unpack(">I", ma[60:64])[0]
        return struct.unpack(">I", ma[code + site : code + site + 4])[0]

    def test_b2s_layout_is_four_one_mb_buffers(self) -> None:
        mag, _ = self._forks(self._b2s_image())
        self.assertEqual(patcher.early_pool_layout(mag), (1, 1, 1, 1))

    def test_stock_layout_is_refused(self) -> None:        # 4 x 256 KB: not whole MB, B2-S baseline missing
        with self.assertRaises(ValueError):
            patcher.early_pool_layout(_make_synthetic_mem_allocator_globals())

    def test_enlarge_kernel_buffers(self) -> None:
        img = self._b2s_image()
        note = patcher.set_early_pool_layout(img, 4, 3)
        mag, ma = self._forks(img)
        self.assertEqual(patcher.early_pool_layout(mag), (4, 3, 1, 1))
        self.assertEqual(struct.unpack(">I", mag[48:52])[0], 0x900008)
        self.assertEqual(note["section_total"], "0x900008")
        self.assertEqual(self._ma_word(ma, 0x440C), 0x3CC00040)          # lis r6,0x40 (4 MB)
        self.assertEqual(self._ma_word(ma, 0x442C), 0x3D400030)          # lis r10,0x30 (3 MB)
        for site in (0x908, 0x44C8, 0x44E8):                              # resident pool + other users unchanged
            self.assertEqual(self._ma_word(ma, site) & 0xFFFF, 0x0010)

    def test_strip_restores_b2s_bytes(self) -> None:      # the 7100 (NuBus) builder strips F-28 this way
        img = self._b2s_image()
        before = self._forks(img)
        patcher.set_early_pool_layout(img, 4, 4)
        self.assertNotEqual(self._forks(img), before)
        patcher.set_early_pool_layout(img, 1, 1)
        self.assertEqual(self._forks(img), before)

    def test_mismatched_memallocators_is_refused(self) -> None:
        img = bytearray(_build_synthetic_copland_disk(_make_synthetic_mem_allocators(real_sites=True)))
        patcher.apply_b2s_patches(img)
        vol = patcher.parse_hfs_volume(img)
        _, files = patcher._parse_catalog_raw(patcher.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
        e = next(f for f in files if f.path.endswith("MemAllocators"))
        ma = bytearray(patcher.read_fork(img, vol, e.d_exts, e.d_lg_len))
        struct.pack_into(">I", ma, 128 + 0x442C, 0x3D400020)              # MemAllocators says 2 MB, globals 1 MB
        patcher.write_fork(img, vol, e.d_exts, ma)
        with self.assertRaises(ValueError):
            patcher.set_early_pool_layout(img, 4, 4)

    def test_size_bounds(self) -> None:
        for bad in ((0, 1), (1, 16)):
            with self.assertRaises(ValueError):
                patcher.set_early_pool_layout(self._b2s_image(), *bad)

    def test_ceiling_picks_smallest_tested_layout(self) -> None:
        for ceiling in (512, 768, 1024, 1280, 1536):
            img = self._b2s_image()
            note = patcher.install_early_pool_for_ceiling(img, ceiling)
            fit = min(c for c in patcher.F28_LAYOUTS if c >= min(ceiling, 1280))
            self.assertEqual(note["ram_ceiling_mb"], fit)
            mag, _ = self._forks(img)
            self.assertEqual(patcher.early_pool_layout(mag)[:2], patcher.F28_LAYOUTS[fit])

    def test_default_ceilings_have_layouts(self) -> None:
        for ceiling in patcher.F28_DEFAULT_CEILING.values():
            self.assertIn(ceiling, patcher.F28_LAYOUTS)


class KernelCoreEvntMaxTests(unittest.TestCase):
    """F-29: KernelCore's 'EVNT' ID category maximum 32,767 -> 131,072 (one instruction)."""

    KERNELCORE = REPO_ROOT / "build/ghidra/bin/KernelCore.pef"

    def test_refuses_unknown_kernelcore(self) -> None:
        with self.assertRaises(ValueError):
            patcher.kernelcore_evnt_max_pef(b"Joy!peffpwpc" + bytes(200))

    def test_new_instruction(self) -> None:
        self.assertEqual(struct.unpack(">I", patcher.KERNELCORE_EVNT_MAX_OLD)[0], 0x38807FFF)   # li r4,32767
        w = struct.unpack(">I", patcher.KERNELCORE_EVNT_MAX_NEW)[0]
        self.assertEqual((w >> 26, (w >> 21) & 31, (w >> 16) & 31), (15, 4, 0))              # addis r4,0,imm
        self.assertEqual((w & 0xFFFF) << 16, 131072)

    @unittest.skipUnless(KERNELCORE.exists(), "D11E4 KernelCore not extracted locally (Apple binary, not tracked)")
    def test_real_kernelcore(self) -> None:
        old = self.KERNELCORE.read_bytes()
        if hashlib.sha256(old).hexdigest() != patcher.KERNELCORE_SHA256:
            self.skipTest("extracted KernelCore is not the D11E4 original")
        new = patcher.kernelcore_evnt_max_pef(old)
        at = struct.unpack(">I", old[60:64])[0] + patcher.KERNELCORE_EVNT_MAX_SITE
        self.assertEqual(new[at : at + 4], patcher.KERNELCORE_EVNT_MAX_NEW)
        self.assertEqual(sum(a != b for a, b in zip(old, new)), 3)            # 38807fff -> 3c800002
        self.assertEqual(len(new), len(old))
        with self.assertRaises(ValueError):                                     # already patched: refused
            patcher.kernelcore_evnt_max_pef(new)


class KeepsakeTests(unittest.TestCase):
    """The tracked PICT build input matches its pinned hash and is a valid PICT v2 file."""

    def test_pict_is_pinned_input(self):
        data = patcher.KEEPSAKE_PICT.read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), patcher.KEEPSAKE_SHA256)

    def test_pict_v2_header(self):
        data = patcher.KEEPSAKE_PICT.read_bytes()
        pic = data[512:]                                             # skip the 512-byte file header
        top, left, bottom, right = struct.unpack(">hhhh", pic[2:10])
        self.assertEqual((bottom - top, right - left), (765, 1024))
        self.assertEqual(pic[10:16], bytes.fromhex("001102ff0c00"))  # version op 2, header op

    def test_macbinary_entry(self):
        mb = patcher._macbinary(patcher.KEEPSAKE_NAME, b"PICT", b"ttxt", b"x" * 3, b"", 0, 0)
        self.assertEqual(mb[2 : 2 + mb[1]].decode("mac_roman"), "Bikes In Beaufort")
        self.assertEqual(mb[65:73], b"PICTttxt")


if __name__ == "__main__":
    unittest.main()
