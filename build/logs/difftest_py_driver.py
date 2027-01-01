"""difftest_py_driver.py — reference driver for the ADR-0009 Phase 3 differential test.

Applies one op to a golden image with b2s_golden_patcher.py's own functions and
writes the result. This committed copy in build/logs/ is the reproducible source;
build/logs/difftest_run.sh runs it with `python3 -I` (the patcher stays frozen
per ADR-0009; a /tmp-only copy is what the 11:08 reboot wiped). The C driver
(difftest_c_driver.c)
applies the identical op spec with libcoplandhost; the two output images must be
byte-identical (SHA-256 equal).

Ops (identical spec on both sides):
  1  write_fork installer pattern: payload 40960 B of (i*7+3)&0xFF plus zero
     padding to d_py_len, into "Copland HD:SystemLogStore" d_exts.
  2  write_fork across an extent boundary: synthetic exts ((480,8),(496,8),
     (0,0)), payload 40960 B — first extent takes 32768 B, second takes 8192 B.
  3  align no-op control: read ct fork (983040 B, already 4096-aligned),
     _align_btree_to_alblk(tree, 4096), write back through ct_exts. Image must
     come out byte-identical to the input.
  4  align padding + write-back: read ct fork, _align_btree_to_alblk(tree, 7168)
     (rem 1024 -> pad 6144 = 12 nodes, len 989184, bthNNodes/bthFree +12),
     then write_fork into "Copland HD:Mac OS Folder:Finder" d_exts.

Usage: python3 difftest_py.py IMAGE OP OUT   (OP in 1..4)
"""
import hashlib
import os
import struct
import sys
from pathlib import Path

ROOT = Path(os.path.abspath(__file__)).parents[2]  # build/logs/<script> -> repo root
sys.path.insert(0, str(ROOT / "tools/image-analysis"))
import b2s_golden_patcher as gp  # noqa: E402

PAYLOAD_LEN = 40960


def build_payload(n: int) -> bytes:
    return bytes((i * 7 + 3) & 0xFF for i in range(n))


def bth(tree) -> tuple:
    return struct.unpack_from(">II", tree, 36)


def main() -> int:
    if len(sys.argv) != 4:
        print("usage: difftest_py.py IMAGE OP OUT", file=sys.stderr)
        return 2
    img_path, op_s, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    op = int(op_s)
    if op < 1 or op > 4:
        print("op must be 1..4", file=sys.stderr)
        return 2

    with open(img_path, "rb") as f:
        img = bytearray(f.read())
    vol = gp.parse_hfs_volume(img)
    print(f"image={img_path} op={op} al_blk_siz={vol.dr_al_blk_siz} ct_fl_sz={vol.ct_fl_sz}")
    ct = gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    _folders, files = gp._parse_catalog_raw(ct)
    print(f"catalog_files={len(files)}")

    if op == 1:
        e = gp._find_catalog_file(files, "Copland HD:SystemLogStore")
        p = build_payload(PAYLOAD_LEN)
        if e.d_py_len < PAYLOAD_LEN:
            raise SystemExit(f"SystemLogStore d_py_len {e.d_py_len} < payload {PAYLOAD_LEN}")
        print(f"op1: file={e.path!r} d_py_len={e.d_py_len} payload={len(p) + (e.d_py_len - len(p))} "
              f"(pattern {len(p)} + {e.d_py_len - len(p)} zeros)")
        gp.write_fork(img, vol, e.d_exts, p + bytes(e.d_py_len - len(p)))
    elif op == 2:
        exts = ((480, 8), (496, 8), (0, 0))
        p = build_payload(PAYLOAD_LEN)
        print(f"op2: synthetic exts {exts} payload={len(p)} "
              f"(extent1 takes {8 * vol.dr_al_blk_siz}, extent2 takes {len(p) - 8 * vol.dr_al_blk_siz})")
        gp.write_fork(img, vol, exts, p)
    elif op == 3:
        tree = gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
        nn, fr = bth(tree)
        print(f"op3: ct tree len={len(tree)} bthNNodes={nn} bthFree={fr}; aligning to 4096 (expect no-op)")
        aligned = gp._align_btree_to_alblk(tree, 4096)
        nn, fr = bth(aligned)
        print(f"op3: after align len={len(aligned)} bthNNodes={nn} bthFree={fr}")
        gp.write_fork(img, vol, vol.ct_exts, aligned)
    elif op == 4:
        tree = gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
        nn, fr = bth(tree)
        print(f"op4: ct tree len={len(tree)} bthNNodes={nn} bthFree={fr}; aligning to 7168")
        aligned = gp._align_btree_to_alblk(tree, 7168)
        nn, fr = bth(aligned)
        print(f"op4: after align len={len(aligned)} bthNNodes={nn} bthFree={fr}")
        e = gp._find_catalog_file(files, "Copland HD:Mac OS Folder:Finder")
        print(f"op4: writing aligned tree into {e.path!r} d_py_len={e.d_py_len}")
        gp.write_fork(img, vol, e.d_exts, aligned)

    digest = hashlib.sha256(img).hexdigest()
    with open(out_path, "wb") as f:
        f.write(img)
    print(f"wrote {out_path} ({len(img)} bytes)")

    # Validate: the output must still parse (APM + MDB + catalog leaf nodes).
    with open(out_path, "rb") as f:
        img2 = bytearray(f.read())
    vol2 = gp.parse_hfs_volume(img2)
    ct2 = gp.read_fork(img2, vol2, vol2.ct_exts, vol2.ct_fl_sz)
    _f2, files2 = gp._parse_catalog_raw(ct2)
    print(f"validate: {out_path} parses, catalog {len(files2)} files")
    print(f"sha256={digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())