#!/usr/bin/env python3
"""Extract a PEF fragment's data fork from a Classic-HFS golden image (read-only) for analysis.

Writes to copland-os/build/ghidra/bin/<HFS path with ':' -> '__'>.pef (git-ignored; Apple
binaries must never be committed) and, with --set-target, points the registered "ghidra" MCP
server at it via build/ghidra/target.txt.

  python3 extract_pef.py --image assets/disk-images/copland_b3_piedmont_256mb_pm7500.img \
      --path "System Libraries:Windows:Windows" [--set-target]
"""
import argparse
import hashlib
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(REPO / "tools" / "binary-analysis"))
import pef_dump  # noqa: E402


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--image", type=Path, required=True, help="HFS disk image (opened read-only)")
    ap.add_argument("--path", required=True, help="HFS path, e.g. 'System Libraries:Windows:Windows'")
    ap.add_argument("--set-target", action="store_true", help="write the output path to build/ghidra/target.txt")
    a = ap.parse_args()
    image = a.image if a.image.is_absolute() else REPO / a.image
    data = pef_dump.load_from_image(image, a.path)
    if not data.startswith(b"Joy!peff"):
        print(f"warning: {a.path} data fork is not a PEF container (starts {data[:8]!r})", file=sys.stderr)
    out_dir = REPO / "build" / "ghidra" / "bin"
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / (a.path.strip(":").replace(":", "__").replace(" ", "_") + ".pef")
    out.write_bytes(data)
    print(f"{out}  {len(data)} B  sha256 {hashlib.sha256(data).hexdigest()}")
    if a.set_target:
        (REPO / "build" / "ghidra" / "target.txt").write_text(f"{out}\n")
        print("target.txt updated; reconnect the 'ghidra' MCP server (/mcp) to switch, or use ghidra_query.py")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
