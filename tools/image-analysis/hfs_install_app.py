#!/usr/bin/env python3
"""
hfs_install_app.py — Install MacBinary II files into a folder of a Copland HFS disk image.

Rule 15: the source image is never modified; the result is written to --out (a copy), unless
--in-place is given. Uses hfsutils (hmount/hcopy -m/hls/humount) with HOME pointed at a
temporary directory so hfsutils' current-volume file (~/.hcwd) never touches the user's home.
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import tempfile
from pathlib import Path


def install(src: Path, dst: Path | None, in_place: bool, folder: str, files: list[Path], partition: int = 1) -> str:
    src = src.resolve()
    if dst is None and not in_place:
        raise SystemExit("Refusing in-place write without --in-place or a distinct --out (Rule 15)")
    dst = src if dst is None else dst.resolve()
    if dst == src and not in_place:
        raise SystemExit("Refusing src == dst without explicit --in-place (Rule 15)")
    if dst != src:
        shutil.copyfile(src, dst)
    with tempfile.TemporaryDirectory(prefix="hfs_install_") as home:
        env = dict(os.environ, HOME=home)

        def run(*cmd: str) -> str:
            r = subprocess.run(cmd, env=env, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"{' '.join(cmd)} failed: {r.stderr.strip()}")
            return r.stdout

        run("hmount", str(dst), str(partition))
        try:
            for f in files:
                run("hcopy", "-m", str(f.resolve()), folder)
            listing = run("hls", "-l", folder)
        finally:
            subprocess.run(["humount"], env=env, capture_output=True)
    return listing


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Install MacBinary II apps into a Copland HFS image folder")
    ap.add_argument("--src", required=True, type=Path)
    ap.add_argument("--out", type=Path, default=None)
    ap.add_argument("--in-place", action="store_true")
    ap.add_argument("--folder", default=":Mac OS Folder:Startup Items:")
    ap.add_argument("files", nargs="+", type=Path, help="MacBinary II (.bin) files")
    args = ap.parse_args(argv)
    print(install(args.src, args.out, args.in_place, args.folder, args.files))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
