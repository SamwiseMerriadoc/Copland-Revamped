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
