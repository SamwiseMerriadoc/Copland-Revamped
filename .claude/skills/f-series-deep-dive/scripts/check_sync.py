#!/usr/bin/env python3
"""Check that an F-series failure is documented everywhere AGENTS.md requires.

  python3 check_sync.py F-23 [--deep-dive path/to/Deep_Dive.md]

Checks (from copland-os/): the deep dive exists and has the required header fields and section
headings; the F-ID appears in the ledger, chronological history, current-status and development
log; documentation/README.md links the deep dive. Exits 1 on any miss.
"""
import argparse
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[4]
DOC = REPO / "documentation"
SYNCED = {
    "ledger": DOC / "testing/B2S_Standardized_Stress_Failure_Ledger.md",
    "history": DOC / "research/Copland_Project_Chronological_History.md",
    "current-status": DOC / "progress/current-status.md",
    "development-log": DOC / "progress/development-log.md",
}
HEADER = ["Document ID", "Date", "Target Platform", "Operating System", "Status"]
# Each entry: accepted heading spellings (F-19 uses "Testing Matrix" and "… Handoff Summary").
SECTIONS = [("Executive Summary",), ("Diagnostic Investigation",), ("Change",),
            ("Verification Matrix", "Testing Matrix"), ("Synchronized Documentation", "Handoff")]
CLASSES = ["VERIFIED", "STRONGLY SUPPORTED", "HYPOTHESIS", "UNKNOWN", "DISPROVEN"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("fid", help="e.g. F-23")
    ap.add_argument("--deep-dive", type=Path)
    a = ap.parse_args()
    n = a.fid.upper().replace("F-", "")
    fid = f"F-{n}"
    dd = a.deep_dive or next(iter(sorted((DOC / "research/findings").glob(f"*Failure_F{n}_Deep_Dive.md"))), None)
    problems = []
    if dd is None or not Path(dd).exists():
        problems.append(f"deep dive not found (expected documentation/research/findings/*Failure_F{n}_Deep_Dive.md)")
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
    for name, p in SYNCED.items():
        if fid not in p.read_text():
            problems.append(f"{name} ({p.relative_to(REPO)}) does not mention {fid}")
    for line in problems:
        print("MISSING:", line)
    print(f"{fid}: {'OK — all AGENTS.md sync points present' if not problems else f'{len(problems)} problem(s)'}")
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())
