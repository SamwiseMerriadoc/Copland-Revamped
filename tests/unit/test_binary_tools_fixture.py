#!/usr/bin/env python3
"""
test_binary_tools_fixture.py — Asset-Free CI Synthetic Fixture Tests (Rule 17)
Verifies:
  1. hfs_inject_pef.py against a synthetic classic HFS APM disk image (Inside Macintosh: Files offsets),
     confirming non-destructive src!=dst enforcement, PEF data-fork replacement, catalog dlen update,
     and byte-identical cfrg resource-fork preservation.
  2. elf2pef.py CFM export-hash function & built B2S_Drivers.pef container header (when present).
"""
import hashlib
import struct
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools/image-analysis"))
sys.path.insert(0, str(REPO_ROOT / "tools/binary-analysis"))

from hfs_inject_pef import inject_pef_into_hfs  # noqa: E402
import elf2pef  # noqa: E402


def build_synthetic_hfs_image(out_path: Path, target_name: str, orig_pef: bytes, rsrc_bytes: bytes) -> None:
    """Build a minimal valid classic HFS APM image (64 KiB) with 1 catalog file."""
    al_blk_sz = 2048
    hfs_start_lba = 4
    al_bl_st = 4  # 4 * 512 = 2048 B past hfs_base
    img = bytearray(65536)

    # LBA 0: Driver Descriptor Map ("ER")
    struct.pack_into(">HHI", img, 0, 0x4552, 512, len(img) // 512)
    # LBA 1: Apple Partition Map ("PM") -> Apple_HFS at LBA 4
    struct.pack_into(">HxxIII", img, 512, 0x504D, 1, hfs_start_lba, (len(img) // 512) - hfs_start_lba)
    img[512 + 48 : 512 + 57] = b"Apple_HFS"

    hfs_base = hfs_start_lba * 512
    mdb = hfs_base + 1024
    img[mdb : mdb + 2] = b"BD"
    struct.pack_into(">I", img, mdb + 20, al_blk_sz)   # drAlBlkSiz
    struct.pack_into(">H", img, mdb + 28, al_bl_st)    # drAlBlSt
    # Catalog file occupies allocation block 0 (2048 B = 4 B-tree nodes of 512 B)
    struct.pack_into(">HH", img, mdb + 150, 0, 1)      # drCTExtRec[0]

    ab_base = hfs_base + al_bl_st * 512

    # B-tree Header Node (node 0 at ab_base + 0)
    n0 = ab_base
    img[n0 + 8] = 0x01                                 # ndType = header
    struct.pack_into(">H", img, n0 + 10, 3)            # ndNRecs
    struct.pack_into(">I", img, n0 + 24, 1)            # bthFNode = node 1
    struct.pack_into(">H", img, n0 + 32, 512)          # bthNodeSize = 512

    # B-tree Leaf Node (node 1 at ab_base + 512)
    n1 = ab_base + 512
    struct.pack_into(">I", img, n1 + 0, 0)             # ndFLink = 0
    img[n1 + 8] = 0xFF                                 # ndType = leaf
    struct.pack_into(">H", img, n1 + 10, 1)            # ndNRecs = 1
    rec_rel = 14
    struct.pack_into(">H", img, n1 + 512 - 2, rec_rel) # record 0 offset table

    # Catalog key + File record (rtype == 2)
    name_b = target_name.encode("mac_roman")
    rec = n1 + rec_rel
    klen = 6 + len(name_b)
    img[rec] = klen
    struct.pack_into(">I", img, rec + 2, 29)           # parent CNID
    img[rec + 6] = len(name_b)
    img[rec + 7 : rec + 7 + len(name_b)] = name_b

    doff = 1 + klen + ((1 + klen) % 2)
    img[rec + doff] = 2                                # cdrType = file record
    struct.pack_into(">I", img, rec + doff + 26, len(orig_pef))
    struct.pack_into(">I", img, rec + doff + 30, al_blk_sz)
    struct.pack_into(">I", img, rec + doff + 36, len(rsrc_bytes))
    struct.pack_into(">HH", img, rec + doff + 74, 2, 2)  # data fork: alloc blocks 2..3 (4096 B)
    struct.pack_into(">HH", img, rec + doff + 86, 4, 1)  # rsrc fork: alloc block 4 (2048 B)

    # Populate initial data & resource forks
    img[ab_base + 2 * al_blk_sz : ab_base + 2 * al_blk_sz + len(orig_pef)] = orig_pef
    img[ab_base + 4 * al_blk_sz : ab_base + 4 * al_blk_sz + len(rsrc_bytes)] = rsrc_bytes
    out_path.write_bytes(bytes(img))


def main() -> int:
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        src_img = tmp / "synthetic_hfs_src.img"
        dst_img = tmp / "synthetic_hfs_dst.img"
        new_pef = tmp / "replacement.pef"

        orig_pef = b"Joy!peffpwpc" + b"\x11" * 100
        repl_pef = b"Joy!peffpwpc" + b"\x22" * 244
        rsrc_cfrg = b"CFRG-RESOURCE-FORK-UNTOUCHED-MARKER" * 4
        new_pef.write_bytes(repl_pef)
        build_synthetic_hfs_image(src_img, "PageAllocator", orig_pef, rsrc_cfrg)

        src_sha_before = hashlib.sha256(src_img.read_bytes()).hexdigest()

        # 1. Rule 15: refusing src == dst without --in-place
        refused = False
        try:
            inject_pef_into_hfs(src_img, "PageAllocator", new_pef, dst_img_path=src_img, in_place=False)
        except ValueError:
            refused = True
        if not refused:
            raise AssertionError("hfs_inject_pef failed to refuse src == dst without --in-place")

        # 2. Non-destructive injection to dst_img
        res = inject_pef_into_hfs(src_img, "PageAllocator", new_pef, dst_img_path=dst_img, in_place=False)
        if res["old_dlen"] != len(orig_pef) or res["new_dlen"] != len(repl_pef):
            raise AssertionError(f"Unexpected dlen transition: {res}")
        if hashlib.sha256(src_img.read_bytes()).hexdigest() != src_sha_before:
            raise AssertionError("Source HFS image was modified during non-destructive injection!")

        dst_bytes = dst_img.read_bytes()
        ab_base = (4 * 512) + (4 * 512)
        if dst_bytes[ab_base + 2 * 2048 : ab_base + 2 * 2048 + len(repl_pef)] != repl_pef:
            raise AssertionError("Injected PEF bytes did not land in target HFS data fork!")
        if dst_bytes[ab_base + 4 * 2048 : ab_base + 4 * 2048 + len(rsrc_cfrg)] != rsrc_cfrg:
            raise AssertionError("Resource fork bytes corrupted during injection!")

    # 3. Verify elf2pef CFM export hash determinism & built B2S_Drivers.pef container
    h1 = elf2pef.pef_compute_hash_word(b"B2S_EthernetMACE_Init")
    if (h1 >> 16) != len("B2S_EthernetMACE_Init"):
        raise AssertionError(f"PEF hash length prefix mismatch: 0x{h1:08x}")

    b2s_pef = REPO_ROOT / "build/pef/B2S_Drivers.pef"
    if b2s_pef.exists():
        raw = b2s_pef.read_bytes()
        if raw[:12] != b"Joy!peffpwpc":
            raise AssertionError("B2S_Drivers.pef missing Joy!peffpwpc container header")

    print("[SYNTHETIC FIXTURE TEST PASS] HFS classic injector + Rule 15 guard + elf2pef CFM hash verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
