#!/usr/bin/env python3
"""run_compare.py — run B3 comparison scenarios (plan B3-NATIVE-CMP-01 §5) on one machine.

  run_compare.py --machine {ref68k,refppc,copland_<machine>} --scenario A-01 [--programs cw,hc]
  run_compare.py --model "Performa 6110CD" --scenario A-04            (B4 model row: machine, CPU, clock)
  run_compare.py --verdict-only build/compare/runs/<run>                (re-derive the verdict of a finished run)

A-01 (first launch + basic action + quit) and A-02 (second launch) run in the same boot, one fresh boot per
program, so a program that hangs cannot affect the next one. Results go to
build/compare/runs/<timestamp>_<scenario>_<machine>/ (screenshots/, result.json). Use montage_compare.py to
put the machines side by side. Run one machine at a time (all share Xvfb :45), except Copland machines inside an
emu_slot.sh slot (rule 10): up to three at once, each on its own display; run dirs get a _slotK suffix.

Verdict (since 2026-12-10 review §3.3): each program gets PASS, FAIL or INVALID and the run the worst of them
(FAIL > INVALID > PASS); the exit code is 0 / 1 / 2. INVALID = the test did not happen as scripted (harness
exception, no boot, a screenshot missing). FAIL = task halts or "Unhandled ... exception" nub messages
(Copland only), or a Stop alert on any screenshot, for a program that is not meant to crash; BusErrProbe
(A-05, A-10) is meant to crash and FAILS if its alert never shows. Not checked automatically: that each click
landed and the intended window appeared; the screenshots stay the record for that.

Disk retention (2026-12-11, `--keep-disks`, default `failed`): each Copland boot runs on a post-run disk
(`scratch.img` in its build/b2s_stress_env/runs/ folder). After the verdict, the disk of a PASS program is
deleted, and that of a FAIL or INVALID program is kept compressed as `scratch.img.zst` (unpack with
`zstd -d --long=27 scratch.img.zst`); `all` keeps every disk compressed, `none` deletes all. The run's
`copland_source.img` (the programs image plus installs, rebuilt on every run) is always deleted. Files the
harness needs from a disk are extracted during the run. Each program's "disks" entry in result.json records
what was done, with the SHA-256 of the uncompressed file.
"""
from __future__ import annotations

import argparse
import json
import os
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


# ---------------------------------------------------------------------------------------------- verdict
# Programs that crash on purpose: BusErrProbe takes an unhandled bus error and the Finder's "unexpectedly quit"
# Stop alert must appear (native 7.5.5 contract, F-24).
EXPECT_CRASH = {"bep", "bep_cw"}


def _stop_alert_refs():
    from PIL import Image
    ref = HERE.parents[1] / "b3_stress_suite/reference/cst15_alert_stop_icon.png"
    with Image.open(ref) as im:
        return im.copy()


def program_verdict(key: str, entry: dict, shots: Path, machine: str, stop_icon=None) -> dict:
    """PASS / FAIL / INVALID for one program entry of result.json (see the module docstring)."""
    from PIL import Image
    find = _find_template()
    fails: list[str] = []
    invalid: list[str] = []
    steps = entry.get("steps", [])
    if not entry.get("completed"):
        invalid.append("did not complete: " + str(entry.get("error", "no error recorded")))
    boots = [s for s in steps if s.get("step") == "boot" and "booted" in s]
    if machine.startswith("copland_") and not any(s.get("booted") for s in boots):
        invalid.append("no successful boot recorded")
    names = [s["step"].split(":shot:", 1) for s in steps if ":shot:" in s.get("step", "")]
    files = [shots / f"{prefix}_{n}.png" for prefix, n in names]
    missing = [f.name for f in files if not f.exists()]
    if missing:
        invalid.append(f"screenshots missing: {missing}")
    halts = sum(s.get("task_halts", 0) for s in steps)
    unhandled = sum(n["count"] for s in steps for n in s.get("notable", []) if "Unhandled" in n["msg"])
    alerts = []
    if stop_icon is not None:
        for f in files:
            if f.exists() and find(Image.open(f).convert("RGB"), stop_icon) is not None:
                alerts.append(f.name)
    crash_expected = key in EXPECT_CRASH
    if crash_expected:
        if not alerts and not invalid:
            fails.append("expected crash alert never appeared")
    else:
        if halts:
            fails.append(f"{halts} task halts")
        if unhandled:
            fails.append(f"{unhandled} unhandled-exception nub messages")
        if alerts:
            fails.append(f"Stop alert on {alerts}")
    verdict = "FAIL" if fails else "INVALID" if invalid else "PASS"
    return {"verdict": verdict, "reasons": fails + invalid, "task_halts": halts, "stop_alert_shots": alerts,
            "crash_expected": crash_expected}


_FIND_TEMPLATE: list = []


def _find_template():
    """run_cst._find_template (exact binarized template match), loaded once."""
    if not _FIND_TEMPLATE:
        import importlib.util
        spec = importlib.util.spec_from_file_location("run_cst", HERE.parents[1] / "b3_stress_suite/run_cst.py")
        rc = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(rc)
        _FIND_TEMPLATE.append(rc._find_template)
    return _FIND_TEMPLATE[0]


def run_verdict(result: dict, run_dir: Path) -> str:
    """Fill result["programs"][k]["verdict"] and result["verdict"]; return the run verdict."""
    icon = _stop_alert_refs()
    order = {"PASS": 0, "INVALID": 1, "FAIL": 2}
    worst = "PASS" if result["programs"] else "INVALID"
    for k, entry in result["programs"].items():
        v = program_verdict(k, entry, run_dir / "screenshots", result["machine"], icon)
        entry["verdict"] = v
        if order[v["verdict"]] > order[worst]:
            worst = v["verdict"]
    result["verdict"] = worst
    result["verdict_basis"] = ("completion, boot, screenshots present, Stop-alert template on every screenshot"
                               + (", LLNub task halts and unhandled-exception messages"
                                  if result["machine"].startswith("copland_") else ""))
    return worst


EXIT = {"PASS": 0, "FAIL": 1, "INVALID": 2}


def retain_disks(result: dict, run_dir: Path, policy: str) -> None:
    """Apply --keep-disks after the verdict (see the module docstring); never raises."""
    import copland_stress_env as E   # on sys.path via machines.py
    if policy not in ("failed", "all", "none"):
        raise ValueError(policy)
    for entry in result["programs"].values():
        verdict = (entry.get("verdict") or {}).get("verdict", "INVALID")
        keep = policy == "all" or (policy == "failed" and verdict != "PASS")
        disks = entry.setdefault("disks", [])
        for st in entry.get("steps", []):
            if st.get("step") == "boot" and st.get("stress_run"):
                rec = E.retain_disk(Path(st["stress_run"]) / "scratch.img", keep)
                if rec:
                    disks.append(rec)
    src = run_dir / "copland_source.img"
    if src.is_file():
        result["copland_source"] = {"sha256": E.sha256_file(src), "size": src.stat().st_size, "deleted": True}
        src.unlink()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    ap.add_argument("--machine", choices=["ref68k", "refppc", *M.COPLAND_KINDS])
    ap.add_argument("--model", default=None, help="named Power Macintosh model (copland_stress_env.MODEL_PROFILES): "
                    "sets the Copland machine, CPU and clock")
    ap.add_argument("--ram-mb", type=int, default=128, help="Copland RAM (PDM boards: SIMM total, 64 or 128)")
    ap.add_argument("--scenario", choices=sorted(SCENARIOS))
    ap.add_argument("--verdict-only", type=Path, metavar="RUN_DIR",
                    help="print the verdict of a finished run (result.json is not rewritten) and exit")
    ap.add_argument("--programs", default=",".join(ORDER),
                    help="A-01/02: program keys (" + ",".join(ORDER) + "); other scenarios: recipe entry names")
    ap.add_argument("--copland-image", type=Path, help="Copland image with the test programs (default build/compare/)")
    ap.add_argument("--copland-overrides", default="", help="JSON: extra StressEnvConfig fields for Copland "
                    "(dissection), e.g. '{\"capture_halts_after\": \"FSWriteFail\", \"capture_reads\": [[8, 4]]}'")
    ap.add_argument("--keep-disks", choices=("failed", "all", "none"), default="failed",
                    help="post-run disks to keep, compressed (default: those of FAIL/INVALID programs)")
    a = ap.parse_args(argv)
    if a.verdict_only:
        res = json.loads((a.verdict_only / "result.json").read_text())
        v = run_verdict(res, a.verdict_only)
        for k, e in res["programs"].items():
            print(f"{k:8} {e['verdict']['verdict']:7} {'; '.join(e['verdict']['reasons'])}")
        print(f"VERDICT {v}")
        return EXIT[v]
    import copland_stress_env as E   # on sys.path via machines.py
    cpu = cpu_mhz = None
    if a.model:
        if a.model not in E.MODEL_PROFILES:
            ap.error(f"unknown model {a.model!r}; one of {sorted(E.MODEL_PROFILES)}")
        board, cpu, cpu_mhz, _, _ = E.MODEL_PROFILES[a.model]
        a.machine = a.machine or f"copland_{board}"
    if not a.machine or not a.scenario:
        ap.error("--machine (or --model) and --scenario are required")
    programs = [p for p in a.programs.split(",") if p]
    if a.scenario in ("A-01", "A-02"):
        bad = [p for p in programs if p not in PROGRAMS]
        if bad:
            ap.error(f"unknown programs {bad}")
    elif a.programs == ",".join(ORDER):
        programs = []          # all recipe entries of the scenario
    sid = "A-01_02" if a.scenario in ("A-01", "A-02") else a.scenario
    # AGENTS.md rule 10: in an emulator slot the run directory name carries the slot, so two parallel runs of the
    # same scenario and machine started in the same second cannot collide (mkdir without exist_ok).
    slot = os.environ.get("COPLAND_EMU_SLOT", "").strip()
    run_dir = M.REPO / "build/compare/runs" / (f"{time.strftime('%Y%m%d_%H%M%S')}_{sid}_{a.machine}" + (f"_slot{slot}" if slot else ""))
    run_dir.mkdir(parents=True)
    m = M.make(a.machine, run_dir, a.copland_image, ram_mb=a.ram_mb, cpu=cpu, cpu_mhz=cpu_mhz)
    if a.copland_overrides:
        ov = json.loads(a.copland_overrides)
        if "capture_reads" in ov:
            ov["capture_reads"] = tuple(tuple(x) for x in ov["capture_reads"])
        if "capture_reg_reads" in ov:
            ov["capture_reg_reads"] = tuple(tuple(x) for x in ov["capture_reg_reads"])
        m.extra_overrides = ov
    result = {"scenario": sid, "machine": a.machine, "model": a.model, "ram_mb": a.ram_mb,
              "programs": {}, "run_dir": str(run_dir),
              "started": time.strftime("%Y-%m-%d %H:%M:%S"),
              # what was tested (review 2026-12-10); per-boot image/ROM/emulator hashes are in each
              # Copland program's "boot" step
              "provenance": {"copland_image": str(a.copland_image) if a.copland_image else None,
                             "copland_image_sha256": E.sha256_file(a.copland_image),
                             "git": E.git_provenance()}}
    log(f"run dir {run_dir}")
    verdict = "INVALID"
    try:
        SCENARIOS[a.scenario](m, programs, result)
    finally:
        result["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
        try:
            verdict = run_verdict(result, run_dir)
        except Exception as exc:   # the run record is kept even if the verdict cannot be computed
            result["verdict"] = "INVALID"
            result["verdict_error"] = f"{type(exc).__name__}: {exc}"
        try:
            retain_disks(result, run_dir, a.keep_disks)
        except Exception as exc:   # cleanup must never lose the run record
            result["disk_retention_error"] = f"{type(exc).__name__}: {exc}"
        (run_dir / "result.json").write_text(json.dumps(result, indent=2) + "\n")
        for k, e in result["programs"].items():
            v = e.get("verdict", {})
            log(f"{k}: {v.get('verdict', '?')} {'; '.join(v.get('reasons', []))}")
        log(f"VERDICT {result.get('verdict')}  result: {run_dir / 'result.json'}")
    return EXIT.get(verdict, 2)


if __name__ == "__main__":
    raise SystemExit(main())
