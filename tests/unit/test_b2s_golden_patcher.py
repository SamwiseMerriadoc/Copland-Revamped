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


def _make_synthetic_mem_allocators() -> bytes:
    """Build a minimal valid PEF container with 5 `lis rX, 4` instructions in sec[0]."""
    sec0_off = 128
    opcodes = [0x3D000004, 0x3CC00004, 0x3D400004, 0x3CE00004, 0x3D600004]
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


def _build_synthetic_copland_disk() -> bytes:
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
        (20, "MemAllocators", 103, _make_synthetic_mem_allocators()),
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

            report = patcher.build_golden_image(src=src, dst=dst, expand_mb=1, gossamer=False)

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
                patcher.build_golden_image(src=dst, dst=dst2, expand_mb=0, gossamer=False)


if __name__ == "__main__":
    unittest.main()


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
