#!/usr/bin/env python3
"""montage_compare.py RUN_DIR... [--out DIR] [--prefix disinf_]: side-by-side screenshots of the same scenario
on several machines. One row per screenshot name (in step order), one column per run directory; a missing
frame is drawn as a grey tile. Writes <out>/<prefix or 'all'>.png (default out: build/compare/montage/)."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from PIL import Image, ImageDraw

REPO = Path(__file__).resolve().parents[3]


def shot_order(run: Path) -> list[str]:
    r = json.loads((run / "result.json").read_text())
    names: list[str] = []
    for prog in r["programs"].values():
        for st in prog["steps"]:
            s = st.get("step", "")
            if ":shot:" in s:
                pfx, _, nm = s.partition(":shot:")
                names.append(f"{pfx}_{nm}")
    return names


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("runs", nargs="+", type=Path)
    ap.add_argument("--out", type=Path, default=REPO / "build/compare/montage")
    ap.add_argument("--prefix", default="")
    ap.add_argument("--scale", type=float, default=0.5)
    a = ap.parse_args()
    order: list[str] = []
    for run in a.runs:
        for n in shot_order(run):
            if n not in order and n.startswith(a.prefix):
                order.append(n)
    w, h = int(640 * a.scale), int(480 * a.scale)
    label_h = 16
    sheet = Image.new("RGB", (len(a.runs) * (w + 4) + 4, len(order) * (h + label_h + 4) + label_h + 4), "white")
    d = ImageDraw.Draw(sheet)
    for c, run in enumerate(a.runs):
        r = json.loads((run / "result.json").read_text())
        d.text((4 + c * (w + 4), 2), r["machine"], fill="black")
    for row, name in enumerate(order):
        y = label_h + 4 + row * (h + label_h + 4)
        d.text((4, y), name, fill="black")
        for c, run in enumerate(a.runs):
            p = run / "screenshots" / f"{name}.png"
            x = 4 + c * (w + 4)
            if p.exists():
                sheet.paste(Image.open(p).convert("RGB").resize((w, h)), (x, y + label_h))
            else:
                d.rectangle([x, y + label_h, x + w, y + label_h + h], fill=(160, 160, 160))
                d.text((x + 8, y + label_h + 8), "no frame", fill="black")
    a.out.mkdir(parents=True, exist_ok=True)
    out = a.out / f"{a.prefix.rstrip('_') or 'all'}.png"
    sheet.save(out)
    print(out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
