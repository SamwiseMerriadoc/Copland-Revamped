"""Probe the pm7500 and gossamer B3 goldens for differential-test op selection.

Read-only. Prints volume geometry, catalog slack, multi-extent file candidates,
and the first files in catalog order. Scratch driver for the ADR-0009 Phase 3
differential test; lives in /tmp only (b2s_golden_patcher.py stays frozen).
"""
import os
import sys
from pathlib import Path

ROOT = Path(os.path.abspath(__file__)).parents[2]  # build/logs/<script> -> repo root
sys.path.insert(0, str(ROOT / "tools/image-analysis"))
import b2s_golden_patcher as gp  # noqa: E402

ASSETS = ROOT / "assets/disk-images"
IMAGES = [
    ("pm7500", f"{ASSETS}/copland_b3_piedmont_256mb_pm7500.img"),
    ("gossamer", f"{ASSETS}/copland_b3_piedmont_256mb_gossamer.img"),
]

for tag, path in IMAGES:
    print(f"===== {tag}: {path} =====")
    with open(path, "rb") as f:
        img = bytearray(f.read())
    vol = gp.parse_hfs_volume(img)
    al = vol.dr_al_blk_siz
    print(f"al_blk_siz={al} ab_base={vol.ab_base} hfs_base={vol.hfs_base}")
    print(f"xt_fl_sz={vol.xt_fl_sz} xt_exts={vol.xt_exts}")
    print(f"ct_fl_sz={vol.ct_fl_sz} ct_exts={vol.ct_exts}")
    ct_cap = sum(cnt for _, cnt in vol.ct_exts) * al
    print(f"ct_capacity={ct_cap} ct_slack={ct_cap - vol.ct_fl_sz}")
    print(f"ct_fl_sz % al = {vol.ct_fl_sz % al}; % 8192 = {vol.ct_fl_sz % 8192}; % 16384 = {vol.ct_fl_sz % 16384}")
    ct = gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
    folders, files = gp._parse_catalog_raw(ct)
    print(f"catalog: {len(files)} files, {len(folders)} folders")
    print("--- multi-extent data forks ---")
    multi = 0
    for e in files:
        nz = [(st, cnt) for st, cnt in e.d_exts if cnt]
        if len(nz) > 1:
            multi += 1
            if multi <= 12:
                ext1_bytes = nz[0][1] * al
                print(f"  {e.path!r} d_py_len={e.d_py_len} exts={nz} first_extent_bytes={ext1_bytes}")
    print(f"  ... {multi} multi-extent files total")
    print("--- first 25 files (catalog order) ---")
    for e in files[:25]:
        nz = [(st, cnt) for st, cnt in e.d_exts if cnt]
        print(f"  {e.path!r} d_py_len={e.d_py_len} r_py_len={e.r_py_len} exts={nz}")
    del img, ct
    print()