#!/usr/bin/env python3
"""
run_b2_5x_stress_listfix.py — Runs the 5x comprehensive Alpha escalating stress test (145s)
on the patched Beta B2 ("Outer Banks") image copland_b2_outer_banks_listfix.img
across PowerPC 601 (2x), 604e (1x), and 750/G3 (2x).
"""
import json, sys
from pathlib import Path

sys.path.insert(0, str(Path("artifacts/copland_emu/b2_outer_banks").resolve()))
import run_b2_5x_stress as base

# Override output dir & label inside run_b2_5x_stress by wrapping cleanly
orig_src = Path("artifacts/copland_emu/b2_outer_banks/run_b2_5x_stress.py").read_text(encoding="utf-8")
patched_src = orig_src.replace('stress_5x', 'stress_5x_listfix').replace('b2_stress_run', 'b2_listfix_run')
ns = {}
exec(compile(patched_src, "run_b2_5x_stress_listfix_exec.py", "exec"), ns)

if __name__ == "__main__":
    img = Path("artifacts/copland_emu/b2_outer_banks/copland_b2_outer_banks_listfix.img").resolve()
    plan = [
        (1, "601"),
        (2, "601"),
        (3, "604e"),
        (4, "750"),
        (5, "750"),
    ]
    all_res = []
    for r_idx, cpu in plan:
        all_res.append(ns["run_one_stress"](r_idx, cpu, img, window=145.0))
    out = Path("artifacts/copland_emu/b2_outer_banks/b2_5x_stress_listfix_report.json")
    out.write_text(json.dumps(all_res, indent=2), encoding="utf-8")
    print("=== ALL 5 PATCHED BETA B2 STRESS RUNS COMPLETE ===", flush=True)
