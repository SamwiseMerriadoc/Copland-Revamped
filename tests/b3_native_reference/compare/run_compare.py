#!/usr/bin/env python3
"""run_compare.py — run B3 comparison scenarios (plan B3-NATIVE-CMP-01 §5) on one machine.

  run_compare.py --machine {ref68k,refppc,copland_pm7500,copland_pmg3dt} --scenario A-01 [--programs cw,hc]

A-01 (first launch + basic action + quit) and A-02 (second launch) run in the same boot, one fresh boot per
program, so a program that hangs cannot affect the next one. Results go to
build/compare/runs/<timestamp>_<scenario>_<machine>/ (screenshots/, result.json). Use montage_compare.py to
put the machines side by side. Run one machine at a time (all share Xvfb :45).
"""
from __future__ import annotations

import argparse
import json
import sys
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import machines as M  # noqa: E402
from scenarios import ORDER, PROGRAMS, SCENARIOS as RECIPES  # noqa: E402

NOTABLE = ("fatal", "SysError", "Unhandled", "Assert", "assert", "not yet implemented", "Mixed Mode")


def log(msg: str) -> None:
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def run_steps(m: M.Machine, steps: list[tuple], prefix: str, record: list[dict]) -> None:
    for st in steps:
        op, *a = st
        t0 = time.time()
        if op == "open":
            m.open_path(a[0])
        elif op == "key":
            m.key(a[0])
        elif op == "text":
            m.text(a[0])
        elif op == "click":
            m.click(a[0], a[1], *(a[2:3]))
        elif op == "drag":
            m.drag(*a)
        elif op == "wiggle":
            m.wiggle()
        elif op == "wait":
            m.wait(a[0])
        elif op == "settle":
            m.settle(a[0], a[1])
        elif op == "shot":
            m.shot(f"{prefix}_{a[0]}")
        ev = m.events()
        entry = {"step": f"{prefix}:{op}" + (f":{a[0]}" if op in ("shot", "key", "open") else ""),
                 "dt": round(time.time() - t0, 1)}
        notable = [e for e in ev if e["type"] == "0x0451" and any(k in e["msg"] for k in NOTABLE)]
        if ev:
            entry["nub_messages"] = len(ev)
            entry["task_halts"] = sum(1 for e in ev if e["type"] == "0x044d")
        if notable:
            uniq: dict[str, int] = {}
            for e in notable:
                uniq[e["msg"]] = uniq.get(e["msg"], 0) + 1
            entry["notable"] = [{"msg": k, "count": v} for k, v in uniq.items()]
            for k, v in uniq.items():
                log(f"  NUB x{v}: {k[:160]}")
        record.append(entry)


def scenario_a01_a02(m: M.Machine, programs: list[str], result: dict) -> None:
    for p in programs:
        prog = PROGRAMS[p]
        rec: list[dict] = []
        entry = {"program": prog["name"], "steps": rec}
        result["programs"][p] = entry
        log(f"{m.name}: {prog['name']}: boot")
        m.log.clear()
        try:
            m.boot()
            rec.extend({"step": "boot", **x} for x in m.log)
            run_steps(m, [("open", prog["open"])], f"{p}_a01", rec)
            run_steps(m, prog["first"], f"{p}_a01", rec)
            run_steps(m, [("open", prog["open"])], f"{p}_a02", rec)
            run_steps(m, prog.get("again", prog["first"]), f"{p}_a02", rec)
            entry["completed"] = True
        except Exception as exc:  # keep going with the next program; the error is part of the result
            entry["completed"] = False
            entry["error"] = f"{type(exc).__name__}: {exc}"
            entry["traceback"] = traceback.format_exc()[-2000:]
            log(f"  ERROR {entry['error']}")
        finally:
            try:
                m.shutdown()
            except Exception as exc:
                entry["shutdown_error"] = str(exc)
        log(f"{m.name}: {prog['name']}: done ({sum(1 for r in rec if r.get('notable'))} steps with notable nub output)")


MARKERS = (b"Copland B3 round trip ClarisWorks", b"Copland B3 round trip HyperCard", b"T4 UNHANDLED")


def scenario_generic(m: M.Machine, sid: str, only: list[str] | None, result: dict) -> None:
    """A-03 .. A-10: one fresh boot per recipe entry, optional installs before and file read-back after."""
    for boot in RECIPES[sid]:
        if only and boot["name"] not in only:
            continue
        rec: list[dict] = []
        entry = {"program": boot["name"], "steps": rec}
        result["programs"][boot["name"]] = entry
        m.installs = list(boot.get("install", []))
        m.log.clear()
        log(f"{m.name}: {sid} {boot['name']}: boot")
        try:
            m.boot()
            rec.extend({"step": "boot", **x} for x in m.log)
            run_steps(m, boot["steps"], boot["name"], rec)
            entry["completed"] = True
        except Exception as exc:
            entry["completed"] = False
            entry["error"] = f"{type(exc).__name__}: {exc}"
            entry["traceback"] = traceback.format_exc()[-2000:]
            log(f"  ERROR {entry['error']}")
        finally:
            try:
                m.shutdown()
            except Exception as exc:
                entry["shutdown_error"] = str(exc)
        if boot.get("extract") and not entry["completed"]:
            entry["extract_error"] = "skipped: the run did not complete (files on the disk would be a previous run's)"
            log("  extract skipped: run did not complete")
        elif boot.get("extract"):
            try:
                img = m.disk_image()
                entry["files"] = M.extract_files(img, boot["extract"], m.run_dir / "extracted", MARKERS)
                for f in entry["files"]:
                    log(f"  file {f['path']} {f['type_creator']} data {f['data_len']} rsrc {f['rsrc_len']} "
                        f"markers {[k for k, v in f['markers'].items() if v]}")
                if not entry["files"]:
                    log("  file: none found")
            except Exception as exc:
                entry["extract_error"] = f"{type(exc).__name__}: {exc}"
                log(f"  extract ERROR {entry['extract_error']}")
        log(f"{m.name}: {sid} {boot['name']}: done")


SCENARIOS = {"A-01": scenario_a01_a02, "A-02": scenario_a01_a02,
             **{k: (lambda sid: lambda m, progs, res: scenario_generic(m, sid, progs, res))(k) for k in RECIPES}}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    ap.add_argument("--machine", required=True, choices=["ref68k", "refppc", "copland_pm7500", "copland_pmg3dt"])
    ap.add_argument("--scenario", required=True, choices=sorted(SCENARIOS))
    ap.add_argument("--programs", default=",".join(ORDER),
                    help="A-01/02: program keys (" + ",".join(ORDER) + "); other scenarios: recipe entry names")
    ap.add_argument("--copland-image", type=Path, help="Copland image with the test programs (default build/compare/)")
    ap.add_argument("--copland-overrides", default="", help="JSON: extra StressEnvConfig fields for Copland "
                    "(dissection), e.g. '{\"capture_halts_after\": \"FSWriteFail\", \"capture_reads\": [[8, 4]]}'")
    a = ap.parse_args(argv)
    programs = [p for p in a.programs.split(",") if p]
    if a.scenario in ("A-01", "A-02"):
        bad = [p for p in programs if p not in PROGRAMS]
        if bad:
            ap.error(f"unknown programs {bad}")
    elif a.programs == ",".join(ORDER):
        programs = []          # all recipe entries of the scenario
    sid = "A-01_02" if a.scenario in ("A-01", "A-02") else a.scenario
    run_dir = M.REPO / "build/compare/runs" / f"{time.strftime('%Y%m%d_%H%M%S')}_{sid}_{a.machine}"
    run_dir.mkdir(parents=True)
    m = M.make(a.machine, run_dir, a.copland_image)
    if a.copland_overrides:
        ov = json.loads(a.copland_overrides)
        if "capture_reads" in ov:
            ov["capture_reads"] = tuple(tuple(x) for x in ov["capture_reads"])
        if "capture_reg_reads" in ov:
            ov["capture_reg_reads"] = tuple(tuple(x) for x in ov["capture_reg_reads"])
        m.extra_overrides = ov
    import copland_stress_env as E   # on sys.path via machines.py
    result = {"scenario": sid, "machine": a.machine, "programs": {}, "run_dir": str(run_dir),
              "started": time.strftime("%Y-%m-%d %H:%M:%S"),
              # what was tested (review 2026-12-10); per-boot image/ROM/emulator hashes are in each
              # Copland program's "boot" step
              "provenance": {"copland_image": str(a.copland_image) if a.copland_image else None,
                             "copland_image_sha256": E.sha256_file(a.copland_image),
                             "git": E.git_provenance()}}
    log(f"run dir {run_dir}")
    try:
        SCENARIOS[a.scenario](m, programs, result)
    finally:
        result["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
        (run_dir / "result.json").write_text(json.dumps(result, indent=2) + "\n")
        log(f"result: {run_dir / 'result.json'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
