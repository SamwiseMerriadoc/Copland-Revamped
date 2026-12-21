#!/usr/bin/env python3
"""Copy every captured guest screenshot into the central ``screenshots/`` repository.

Owner directive (2026-11-30): all screenshots from that date forward are copied automatically.
Called by the two capture points in the test harnesses:

* ``tests/b2s_stress_env/copland_stress_env.py`` (``CoplandStressSession.snapshot`` and the final
  closed-loop seek grab at session close) -- B2-S stress suites, CST suite, F-series reruns;
* ``tests/integration/copland_a2_harness.save_frame_png`` -- shared by the older integration and
  regression scripts.

Layout (see ``screenshots/README.md``): ``screenshots/<YYYY-MM-DD>/<run-id>_<machine>/<name>.png``
plus one row per image in ``screenshots/index.csv``. Archiving never raises into the harness: a
failure is reported on stderr and the test carries on.

Environment:
  COPLAND_SCREENSHOT_ROOT        override the destination root (used by the unit test)
  COPLAND_NO_SCREENSHOT_ARCHIVE  set to 1 to disable archiving for a run
"""
from __future__ import annotations

import csv
import fcntl
import hashlib
import os
import re
import shutil
import sys
import time
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
FIELDS = ["date", "run", "machine", "cpu", "ram_mb", "verdict", "file", "source", "sha256"]
_RUN_TS = re.compile(r"^(\d{4})(\d{2})(\d{2})_\d{6}")
_MACHINE = re.compile(r"(pm7500|pmg3dt)")
_PROCESS_STAMP = time.strftime("%Y%m%d_%H%M%S")


def archive_root() -> Path:
    return Path(os.environ.get("COPLAND_SCREENSHOT_ROOT", REPO_ROOT / "screenshots"))


def _sha256(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def _run_id_for(png: Path) -> str:
    parent = png.parent
    return parent.parent.name if parent.name == "screenshots" else parent.name


def archive_screenshot(png: Path | str, run_id: str | None = None, machine: str | None = None,
                       meta: dict[str, Any] | None = None) -> Path | None:
    """Copy ``png`` into the central repository and index it. Returns the archived path."""
    if os.environ.get("COPLAND_NO_SCREENSHOT_ARCHIVE") == "1":
        return None
    try:
        src = Path(png).resolve()
        if not src.is_file():
            return None
        meta = dict(meta or {})
        run = run_id or _run_id_for(src)
        if not _RUN_TS.match(run):
            run = f"{_PROCESS_STAMP}_{run}"
        if not machine:
            m = _MACHINE.search(run) or _MACHINE.search(str(src))
            machine = m.group(1) if m else "unknown"
        folder = run if machine in run else f"{run}_{machine}"
        y, mo, d = _RUN_TS.match(run).groups()
        root = archive_root()
        dest_dir = root / f"{y}-{mo}-{d}" / folder
        dest_dir.mkdir(parents=True, exist_ok=True)
        digest = _sha256(src)
        index = root / "index.csv"
        # One advisory lock (on index.csv itself) covers choosing the destination name, copying the file and
        # appending the row, so concurrent harnesses (one per emulator) neither pick the same name nor write
        # the header twice nor interleave rows. The row is flushed before the lock is released.
        with open(index, "a+", newline="") as f:
            fcntl.flock(f, fcntl.LOCK_EX)
            try:
                dest = dest_dir / src.name
                n = 2
                while dest.exists() and _sha256(dest) != digest:
                    dest = dest_dir / f"{src.stem}_{n}{src.suffix}"
                    n += 1
                if dest.exists():          # identical file already archived under this name
                    return dest
                shutil.copy2(src, dest)
                try:
                    source = str(src.relative_to(REPO_ROOT.parent))
                except ValueError:
                    source = str(src)
                row = {"date": f"{y}-{mo}-{d}", "run": folder, "machine": machine,
                       "cpu": meta.get("cpu", ""), "ram_mb": meta.get("ram_mb", ""),
                       "verdict": meta.get("verdict", ""), "file": str(dest.relative_to(root)),
                       "source": source, "sha256": digest}
                f.seek(0)
                empty = f.read(1) == ""
                w = csv.DictWriter(f, fieldnames=FIELDS, lineterminator="\n")
                if empty:
                    w.writeheader()
                w.writerow(row)
                f.flush()
            finally:
                fcntl.flock(f, fcntl.LOCK_UN)
        return dest
    except Exception as exc:  # never break a test run over archiving
        print(f"[screenshot_archive] WARNING: could not archive {png}: {exc}", file=sys.stderr)
        return None


if __name__ == "__main__":
    import argparse

    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("png", nargs="+", type=Path)
    ap.add_argument("--run-id")
    ap.add_argument("--machine", choices=["pm7500", "pmg3dt"])
    a = ap.parse_args()
    for p in a.png:
        print(archive_screenshot(p, a.run_id, a.machine))
