#!/usr/bin/env python3
"""make_copland_programs_image.py — install the B3 comparison test programs on a copy of a Copland B3 golden.

Comparison plan B3-NATIVE-CMP-01 §1: Copland is a PowerPC machine, so it gets the program set that the
PowerPC reference's installers produced (fat applications keep their PowerPC code). The files are copied
byte-for-byte (both forks + Finder info, via MacBinary/hfsutils) from the PPC reference's
pre-first-launch image `s755_reference_programs_v1.img`, so all three machines start from the same files.

Mapping (7.5.5 → Copland):
  :ClarisWorks 4.0 Folder:, :HyperCard 2.3:, :MacDraw Pro Folder:, :TeachText   → volume root (as on the reference)
  :Test Programs:<program>:                                                     → :Test Programs:<program>:
  :System Folder:{Claris, Control Panels, Extensions, Fonts, Preferences} items → :Mac OS Folder:<same folder>:
  BusErrProbe (build/busprobe/BusErrProbe.bin)                                  → :BusErrProbe:
Not copied: installers and disk images (already installed), Glider PRO, After Dark and SoundMaster (dropped from the
test programs by the owner, 2026-12-02), Apple Menu/Launcher aliases (they point at the reference's volume), MacsBug (not installed on the
references either).

Rule 15: the golden is copied first; only the copy is written. No emulator may be using either image.
Usage: make_copland_programs_image.py [--machine pm7500|pmg3dt] [--out PATH]
"""
from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
GOLDEN = {"pm7500": REPO / "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img",
          "pmg3dt": REPO / "assets/disk-images/copland_b3_piedmont_256mb_gossamer.img"}
PPC_REF = REPO / "build/s755_reference/s755_reference_programs_v1.img"
BUSPROBE = REPO / "build/busprobe/BusErrProbe.bin"

# (source path on the PPC reference, destination parent on Copland)
TREES = [
    (":ClarisWorks 4.0 Folder:", ":"),
    (":HyperCard 2.3:", ":"),
    (":MacDraw Pro Folder:", ":"),
    (":Test Programs:Disinfectant 3.7.1:", ":Test Programs:"),
    (":Test Programs:Lemmings 1.5.2:", ":Test Programs:"),
    (":Test Programs:ResEdit 2.1.3:", ":Test Programs:"),
    (":Test Programs:TattleTech 2.84ƒ:", ":Test Programs:"),
    (":System Folder:Claris:", ":Mac OS Folder:"),
]
FILES = [
    (":TeachText", ":"),
    *[(f":System Folder:Extensions:{n}", ":Mac OS Folder:Extensions:") for n in (
        "Apple Modem Tool", "Claris Kermit Tool", "Screen Posters", "Serial Tool", "TTY Tool", "Text Preview",
        "Text Tool", "VT102 Tool", "XMODEM Tool")],
    *[(f":System Folder:Fonts:{n}", ":Mac OS Folder:Fonts:") for n in (
        "Arial MT Cn Lt", "Bodoni MT Ultra Bold", "Gill Sans Condensed Bold", "Klang MT", "New Berolina MT",
        "Old English Text MT", "Script MT Bold")],
    *[(f":System Folder:Preferences:{n}", ":Mac OS Folder:Preferences:") for n in (
        "Claris Fonts", "FileMaker Prefs", "Screen Posters Prefs")],
]
EXCLUDE: list[str] = []


class HFS:
    def __init__(self) -> None:
        self.home = Path(tempfile.mkdtemp(prefix="cmpimg_"))
        self.env = dict(os.environ, HOME=str(self.home))

    def __call__(self, *args: str | bytes | Path) -> bytes:
        a = [x if isinstance(x, bytes) else str(x).encode("mac_roman") for x in args]
        r = subprocess.run(a, env=self.env, capture_output=True)
        if r.returncode:
            raise RuntimeError(f"{args}: {r.stderr.decode(errors='replace')}")
        return r.stdout


def collect(h: HFS, src: str, store: Path) -> list[tuple[bytes, Path | None]]:
    """MacBinary copies of every file under src (a folder path ending ':' or a single file path)."""
    items: list[tuple[bytes, Path | None]] = []
    s = src.encode("mac_roman")
    if not s.endswith(b":"):
        f = store / f"{len(list(store.iterdir())):05d}.bin"
        h("hcopy", "-m", s, f)
        return [(s, f)]

    def walk(d: bytes) -> None:
        if any(d == e.encode("mac_roman") for e in EXCLUDE):
            return
        items.append((d, None))
        for line in h("hls", "-a", "-1", "-F", d).split(b"\n"):
            if not line:
                continue
            isdir = line.endswith(b":")
            nm = line[:-1] if (isdir or line.endswith(b"*")) else line
            if isdir:
                walk(d + nm + b":")
            else:
                f = store / f"{len(list(store.iterdir())):05d}.bin"
                h("hcopy", "-m", d + nm, f)
                items.append((d + nm, f))
    walk(s)
    return items


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--machine", choices=sorted(GOLDEN), default="pm7500")
    ap.add_argument("--out", type=Path)
    ap.add_argument("--golden", type=Path, help="source Copland image (default: the promoted golden for --machine), "
                    "e.g. a staged build/staged/*.img")
    a = ap.parse_args()
    out = (a.out or REPO / f"build/compare/copland_b3_programs_{a.machine}.img").resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    golden = (a.golden or GOLDEN[a.machine]).resolve()
    if out == golden or out == GOLDEN[a.machine].resolve():
        raise SystemExit("Refusing to write the golden image (Rule 15)")
    for p in (golden, PPC_REF, BUSPROBE):
        if not p.exists():
            raise SystemExit(f"missing: {p}")
    store = Path(tempfile.mkdtemp(prefix="cmpstore_"))
    h = HFS()
    # 1. read everything from a reflink copy of the reference (never mount the reference itself)
    ref_copy = store.parent / (store.name + "_ref.img")
    subprocess.run(["cp", "--reflink=auto", str(PPC_REF), str(ref_copy)], check=True)
    h("hmount", ref_copy, "1")
    plan = []
    for src, dst in TREES + FILES:
        plan.append((src, dst, collect(h, src, store)))
    h("humount")
    ref_copy.unlink()
    # 2. write them into a copy of the golden
    shutil.copyfile(golden, out)
    h("hmount", out, "1")
    h("hmkdir", ":Test Programs")
    h("hmkdir", ":BusErrProbe")
    h("hcopy", "-m", BUSPROBE, ":BusErrProbe:")
    nfiles = 0
    for src, dst, items in plan:
        sb, db = src.encode("mac_roman"), dst.encode("mac_roman")
        if not sb.endswith(b":"):
            h("hcopy", "-m", items[0][1], db)
            nfiles += 1
            continue
        top = sb.rstrip(b":").rsplit(b":", 1)[-1]
        for p, f in items:
            rel = p[len(sb):]
            if f is None:
                h("hmkdir", db + top + (b":" + rel[:-1] if rel else b""))
            else:
                parent = (db + top + b":" + rel).rsplit(b":", 1)[0] + b":"
                h("hcopy", "-m", f, parent)
                nfiles += 1
    free = [ln for ln in h("hvol").decode(errors="replace").splitlines() if "free" in ln]
    h("humount")
    shutil.rmtree(store)
    sha = hashlib.sha256(out.read_bytes()).hexdigest()
    print(f"{out}: {nfiles} files from {PPC_REF.name} + BusErrProbe; {' '.join(free).strip()}; sha256 {sha}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
