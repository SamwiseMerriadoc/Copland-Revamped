#!/usr/bin/env python3
"""Check that an F-series or FBB failure is documented everywhere AGENTS.md rule 6 requires.

  python3 check_sync.py F-30 [--deep-dive path/to/F-30_slug.md]
  python3 check_sync.py FBB-13

Checks (from copland-os/, rule 6 as changed by ADR-0011 on 2026-12-17): the deep dive
documentation/failures/<ID>_<slug>.md exists and has the required header fields, section headings
and evidence classes; the ID has a row in documentation/failures/LEDGER.md and a line in CHANGELOG.md;
documentation/README.md links the deep dive. Exits 1 on any miss.
"""
import argparse
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[4]
DOC = REPO / "documentation"
# Each entry: the files that count (any one). Changelog entries up to 2026-12-17 are archived (ADR-0011 P4).
SYNCED = {
    "ledger": [DOC / "failures/LEDGER.md"],
    "changelog": [REPO / "CHANGELOG.md", DOC / "archive/history/CHANGELOG_to_2026-12-17.md"],
}
HEADER = ["Document ID", "Date", "Target Platform", "Operating System", "Status"]
# Each entry: accepted heading spellings (F-19 uses "Testing Matrix" and "… Handoff Summary").
SECTIONS = [("Executive Summary",), ("Diagnostic Investigation",), ("Change",),
            ("Verification Matrix", "Testing Matrix"), ("Synchronized Documentation", "Handoff")]
CLASSES = ["VERIFIED", "STRONGLY SUPPORTED", "HYPOTHESIS", "UNKNOWN", "DISPROVEN"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("fid", help="e.g. F-30 or FBB-13")
    ap.add_argument("--deep-dive", type=Path)
    a = ap.parse_args()
    m = re.fullmatch(r"(FBB|F)-?0*(\d+)", a.fid.upper())
    if not m:
        ap.error("ID must look like F-30 or FBB-13")
    fid = f"F-{int(m.group(2)):02d}" if m.group(1) == "F" else f"FBB-{int(m.group(2))}"
    dd = a.deep_dive or next(iter(sorted((DOC / "failures").glob(f"{fid}_*.md"))), None)
    problems = []
    if dd is None or not Path(dd).exists():
        problems.append(f"deep dive not found (expected documentation/failures/{fid}_<slug>.md)")
    else:
        text = Path(dd).read_text()
        for h in HEADER:
            if not re.search(rf"\*\*{h}:\*\*", text):
                problems.append(f"deep dive header missing **{h}:**")
        heads = "\n".join(l for l in text.splitlines() if l.startswith("## "))
        for alts in SECTIONS:
            if not any(s.lower() in heads.lower() for s in alts):
                problems.append(f"deep dive has no '## …{alts[0]}…' section")
        if not any(c in text for c in CLASSES):
            problems.append("deep dive uses none of the evidence classes " + "/".join(CLASSES))
        readme = (DOC / "README.md").read_text()
        if Path(dd).name not in readme:
            problems.append(f"documentation/README.md does not link {Path(dd).name}")
    for name, paths in SYNCED.items():
        if not any(re.search(rf"(?<![\w-]){re.escape(fid)}(?!\d)", p.read_text()) for p in paths):
            problems.append(f"{name} ({paths[0].relative_to(REPO)}) does not mention {fid}")
    for line in problems:
        print("MISSING:", line)
    print(f"{fid}: {'OK — all AGENTS.md sync points present' if not problems else f'{len(problems)} problem(s)'}")
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())
