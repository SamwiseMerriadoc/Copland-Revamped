#!/usr/bin/env python3
"""
run_b2s_standardized_stress.py — Standardized Adversarial Stress Test Suite for Copland D11E4.

Goal: Force OS failures across Process/Memory, Window/Menu/Finder, HFS File/Copy,
Low-RAM Starvation (32 MB), High-RAM Multi-CPU (256 MB on 604e & 750), and ADB Input/Fuzz
subsystems, capturing exact LLNub debug/exception codes (0x0451, 0x044d, 0x044c),
framebuffer freeze detection, and screenshots for forensic documentation.

Usage:
    python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests all
    python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 1,2,3
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import time
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from copland_stress_env import (  # noqa: E402
    DEFAULT_ENV_ROOT,
    CoplandStressSession,
    StressEnvConfig,
    add_common_stress_args,
    apply_common_stress_args,
    xdo,
)


def img_sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()[:16] if path.exists() else "missing"


def panel_step_verdict(verdict: str, opened: bool, finder_front: bool = True) -> str:
    """A step that was to open the control panel did not survive it just because nothing crashed. If the Finder
    could not be brought to the front, the panel was never asked for, and the verdict says that instead."""
    if verdict != "SURVIVED":
        return verdict
    if not finder_front:
        return "FINDER_NOT_IN_FRONT"
    return verdict if opened else "PANEL_NOT_OPENED"


def target_verdict(verdict: str, exercised: bool) -> str:
    """A test whose evidence does not show that it reached its target is not passed."""
    return "TARGET_NOT_EXERCISED" if verdict == "SURVIVED" and not exercised else verdict


def format_fault_summary(faults: list[dict[str, Any]]) -> list[dict[str, Any]]:
    out = []
    for f in faults:
        entry: dict[str, Any] = {
            "t_sec": f.get("t"),
            "type_hex": f.get("type_hex"),
            "seq": f.get("seq"),
        }
        if "msg" in f:
            entry["debug_msg"] = f["msg"]
        if "decoded_044d" in f:
            entry["exception_044d"] = f["decoded_044d"]
        elif f.get("compact"):
            entry["exception_044d"] = {"compact": True, "raw_hex": f["raw_hex"]}
        if "status" in f:
            entry["status"] = f["status"]
        out.append(entry)
    return out


def run_stress_01_concurrent_apps() -> dict[str, Any]:
    """STRESS-01: Launch all 5 native APPLs concurrently without quitting + Finder dialogs."""
    cfg = StressEnvConfig(run_name="STRESS_01_concurrent_5apps", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    opened = True  # only a panel that was tried and did not show fails the step
    finder = True
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-01", "name": "Concurrent 5-App Launch", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> Mac OS 8 Applications, launch GXSlidemaster, Sounds & Monitors, StartupOpenTptATBC
        app_seqs = [
            ("Open_CoplandHD", [None], 3.0),
            ("Open_MacOS8Apps", ["mac os 8"], 3.0),
            ("Launch_GXSlidemaster", ["gx"], 14.0),
            ("Switch_Finder_and_SoundsMonitors", None, 0.0),
        ]
        # Open Copland HD -> Mac OS 8 Applications -> GXSlidemaster
        for label, keys, wait_s in app_seqs[:3]:
            ev_i = len(s.events)
            for k in keys:
                if k is not None:
                    s.press_keys(k)
                    s.drain(0.8, handle_llnub=True)
                s.cmd_key("o")
                s.drain(wait_s, handle_llnub=True)
            v, flt = s.verdict(ev_i)
            steps_log.append({"step": label, "verdict": v, "faults": format_fault_summary(flt)})
            if v != "SURVIVED":
                break

        s.snapshot("01_after_gx")

        if s.verdict()[0] == "SURVIVED":
            # GXSlidemaster is in front: bring the Finder forward, then open "Sounds & Monitors" from it
            ev_i = len(s.events)
            finder = s.bring_finder_to_front()
            opened = False
            if finder:
                s.cmd_key("w")  # close "Mac OS 8 Applications": Copland HD's window is the front one again
                s.drain(1.5, handle_llnub=True)
                opened = s.open_sounds_monitors(hd_window_open=True, wait=14.0)
            v, flt = s.verdict(ev_i)
            v = panel_step_verdict(v, opened, finder)
            steps_log.append({"step": "Launch_SoundsMonitors_concurrent", "verdict": v, "panel_opened": opened, "faults": format_fault_summary(flt)})
            s.snapshot("02_after_monitors")

        # Launch AppleTalk Setup and Chooser directly from Apple Menu while GX + Sounds & Monitors are open!
        for menu_label, y_target, shot_name in [
            ("AppleMenu_AppleTalkSetup", 52, "03_after_appletalk"),
            ("AppleMenu_Chooser", 70, "04_after_chooser"),
        ]:
            if s.verdict()[0] != "SURVIVED":
                break
            ev_i = len(s.events)
            s.drag_menu(22, 10, 22, y_target)
            s.drain(12.0, handle_llnub=True)
            v, flt = s.verdict(ev_i)
            steps_log.append({"step": menu_label, "verdict": v, "faults": format_fault_summary(flt)})
            s.snapshot(shot_name)

        # Trigger Finder Find (Cmd+F) while all apps are open
        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            front = s.bring_finder_to_front()
            finder = finder and front
            if front:
                s.cmd_key("f")
                s.drain(6.0, handle_llnub=True)
            v, flt = s.verdict(ev_i)
            v = panel_step_verdict(v, True, front)
            steps_log.append({"step": "Finder_CmdF_UnderLoad", "verdict": v, "faults": format_fault_summary(flt)})
            s.snapshot("05_final_state")

        verdict, all_faults = s.verdict()
        verdict = panel_step_verdict(verdict, opened, finder)
        report = s.save_report({"id": "STRESS-01", "steps": steps_log, "verdict": verdict})
        return {
            "id": "STRESS-01",
            "name": "Concurrent Multi-App Launch & Memory Pressure (128 MB, 601)",
            "ram_mb": 128,
            "cpu": "601",
            "verdict": verdict,
            "fault_count": len(all_faults),
            "faults": format_fault_summary(all_faults),
            "steps": steps_log,
            "run_dir": str(s.run_dir),
            "report": str(report),
        }
    finally:
        s.close()


def run_stress_02_menu_window_storm() -> dict[str, Any]:
    """STRESS-02: Rapid menu bar + 275-item System Libraries folder + View mode cycling + Cmd+I/F storm."""
    cfg = StressEnvConfig(run_name="STRESS_02_menu_window_storm", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-02", "name": "Menu & Window Storm", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> Mac OS Folder -> System Libraries (275 items!)
        ev_i = len(s.events)
        for kw in (None, "mac os f", "system l"):
            if kw is not None:
                s.press_keys(kw)
                s.drain(0.8, handle_llnub=True)
            s.cmd_key("o")
            s.drain(4.0, handle_llnub=True)
        v, flt = s.verdict(ev_i)
        steps_log.append({"step": "Open_SystemLibraries_275items", "verdict": v, "faults": format_fault_summary(flt)})
        shot_pre = s.snapshot("01_syslibs_open")

        # 2. Cycle View menu modes rapidly on the 275-item folder (View menu at x=126, y=10 -> items at y=30, 50, 70, 90)
        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            for vy in (30, 50, 70, 90, 30, 50):
                s.drag_menu(126, 10, 126, vy, hold_sec=0.35)
                s.drain(2.5, handle_llnub=True)
                if s.verdict(ev_i)[0] != "SURVIVED":
                    break
            v, flt = s.verdict(ev_i)
            steps_log.append({"step": "ViewMode_Storm_275items", "verdict": v, "faults": format_fault_summary(flt)})
            s.snapshot("02_after_view_storm")

        # 3. Rapid Cmd+I (Get Info) + Cmd+F (Find) + Edit->Show Clipboard + Cmd+W close storm
        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            for _ in range(3):
                s.cmd_key("i")
                s.drain(1.8, handle_llnub=True)
                s.cmd_key("w")
                s.drain(1.0, handle_llnub=True)
            s.cmd_key("f")
            s.drain(3.0, handle_llnub=True)
            s.drag_menu(90, 10, 90, 134, hold_sec=0.4)  # Edit -> Show Clipboard
            s.drain(2.5, handle_llnub=True)
            for _ in range(5):
                s.cmd_key("w")
                s.drain(0.8, handle_llnub=True)
            v, flt = s.verdict(ev_i)
            steps_log.append({"step": "Rapid_GetInfo_Find_Clipboard_Close", "verdict": v, "faults": format_fault_summary(flt)})

        shot_post = s.snapshot("03_final_state")
        verdict, all_faults = s.verdict()
        if verdict == "SURVIVED" and img_sha256(shot_pre) == img_sha256(shot_post):
            verdict = "UI_FREEZE_SUSPECTED"
        report = s.save_report({"id": "STRESS-02", "steps": steps_log})
        return {
            "id": "STRESS-02",
            "name": "Menu Bar, 275-Item Folder & Window Storm (128 MB, 601)",
            "ram_mb": 128,
            "cpu": "601",
            "verdict": verdict,
            "fault_count": len(all_faults),
            "faults": format_fault_summary(all_faults),
            "steps": steps_log,
            "run_dir": str(s.run_dir),
            "report": str(report),
        }
    finally:
        s.close()


def run_stress_03_hfs_copy_thrash() -> dict[str, Any]:
    """STRESS-03: HFS New Folder (Cmd+N x5), Duplicate (Cmd+D x4), and Trash operations."""
    cfg = StressEnvConfig(run_name="STRESS_03_hfs_copy_thrash", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-03", "name": "HFS Copy & Folder Thrash", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD
        ev_i = len(s.events)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        # 2. Rapidly create 5 New Folders (Cmd+N)
        for i in range(5):
            s.cmd_key("n")
            s.drain(1.5, handle_llnub=True)
            s.press_keys(f"t{i}")
            xdo(cfg.display, "key", "Return")
            s.drain(1.0, handle_llnub=True)
            if s.verdict(ev_i)[0] != "SURVIVED":
                break
        v, flt = s.verdict(ev_i)
        steps_log.append({"step": "Create_5_Folders_CmdN", "verdict": v, "faults": format_fault_summary(flt)})
        s.snapshot("01_after_new_folders")

        # 3. Duplicate "System Log File" 4 times rapidly (Cmd+D -> hits Copy.cp + FSObject.cp!)
        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            s.press_keys("system log")
            s.drain(1.0, handle_llnub=True)
            for _ in range(4):
                s.cmd_key("d")
                s.drain(3.0, handle_llnub=True)
                if s.verdict(ev_i)[0] != "SURVIVED":
                    break
            v, flt = s.verdict(ev_i)
            steps_log.append({"step": "Duplicate_SystemLogFile_x4", "verdict": v, "faults": format_fault_summary(flt)})
            s.snapshot("02_after_duplicates")

        # 4. Select All (Cmd+A) + Get Info (Cmd+I) on all items at once!
        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            s.cmd_key("a")
            s.drain(1.2, handle_llnub=True)
            s.cmd_key("i")
            s.drain(5.0, handle_llnub=True)
            v, flt = s.verdict(ev_i)
            steps_log.append({"step": "SelectAll_GetInfo_Burst", "verdict": v, "faults": format_fault_summary(flt)})
            s.snapshot("03_final_state")

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-03", "steps": steps_log})
        return {
            "id": "STRESS-03",
            "name": "HFS File Duplication, Folder Creation & Bulk Info Thrash (128 MB, 601)",
            "ram_mb": 128,
            "cpu": "601",
            "verdict": verdict,
            "fault_count": len(all_faults),
            "faults": format_fault_summary(all_faults),
            "steps": steps_log,
            "run_dir": str(s.run_dir),
            "report": str(report),
        }
    finally:
        s.close()


def run_stress_04_low_ram_32mb() -> dict[str, Any]:
    """STRESS-04: Low-RAM starvation (32 MB RAM) + GXSlidemaster + System Libraries."""
    cfg = StressEnvConfig(run_name="STRESS_04_low_ram_32mb", ram_mb=32, cpu="601", desktop_wait_sec=50.0)
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-04", "name": "Low-RAM 32 MB Starvation", "verdict": "BOOT_FAILED", "faults": []}
        v, flt = s.verdict()
        steps_log.append({"step": "Boot_32MB_Desktop", "verdict": v, "faults": format_fault_summary(flt)})
        s.snapshot("00_desktop_32mb")

        if v == "SURVIVED":
            ev_i = len(s.events)
            for kw, w in [(None, 4.0), ("mac os 8", 4.0), ("gx", 16.0)]:
                if kw is not None:
                    s.press_keys(kw)
                    s.drain(1.0, handle_llnub=True)
                s.cmd_key("o")
                s.drain(w, handle_llnub=True)
                if s.verdict(ev_i)[0] != "SURVIVED":
                    break
            v2, flt2 = s.verdict(ev_i)
            steps_log.append({"step": "Launch_GXSlidemaster_32MB", "verdict": v2, "faults": format_fault_summary(flt2)})
            s.snapshot("01_after_gx_32mb")

        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            s.drag_menu(22, 10, 22, 52)  # AppleTalk Setup via Apple Menu
            s.drain(12.0, handle_llnub=True)
            v3, flt3 = s.verdict(ev_i)
            steps_log.append({"step": "Launch_AppleTalk_32MB", "verdict": v3, "faults": format_fault_summary(flt3)})
            s.snapshot("02_final_32mb")

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-04", "steps": steps_log})
        return {
            "id": "STRESS-04",
            "name": "Low-RAM Starvation Torture (32 MB, 601)",
            "ram_mb": 32,
            "cpu": "601",
            "verdict": verdict,
            "fault_count": len(all_faults),
            "faults": format_fault_summary(all_faults),
            "steps": steps_log,
            "run_dir": str(s.run_dir),
            "report": str(report),
        }
    finally:
        s.close()


def run_stress_05_high_ram_cpu(cpu: str) -> dict[str, Any]:
    """STRESS-05: High-RAM (256 MB) on 604e / 750 G3 CPUs + GXSlidemaster & Sounds & Monitors."""
    tid = f"STRESS-05-{cpu}"
    cfg = StressEnvConfig(run_name=f"STRESS_05_256mb_{cpu}", ram_mb=256, cpu=cpu, desktop_wait_sec=45.0)
    s = CoplandStressSession(cfg)
    steps_log = []
    opened = True
    finder = True
    try:
        if not s.start_and_boot_desktop():
            return {"id": tid, "name": f"256 MB High-RAM ({cpu})", "verdict": "BOOT_FAILED", "faults": []}
        v, flt = s.verdict()
        steps_log.append({"step": f"Boot_256MB_{cpu}", "verdict": v, "faults": format_fault_summary(flt)})
        s.snapshot(f"00_desktop_256mb_{cpu}")

        if v == "SURVIVED":
            ev_i = len(s.events)
            finder = s.bring_finder_to_front()
            opened = finder and s.open_sounds_monitors(hd_window_open=False, wait=16.0)
            v2, flt2 = s.verdict(ev_i)
            v2 = panel_step_verdict(v2, opened, finder)
            steps_log.append({"step": f"Launch_SoundsMonitors_256MB_{cpu}", "verdict": v2, "panel_opened": opened, "faults": format_fault_summary(flt2)})
            s.snapshot(f"01_monitors_256mb_{cpu}")

        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            s.drag_menu(22, 10, 22, 52)  # AppleTalk Setup
            s.drain(12.0, handle_llnub=True)
            v3, flt3 = s.verdict(ev_i)
            steps_log.append({"step": f"Launch_AppleTalk_256MB_{cpu}", "verdict": v3, "faults": format_fault_summary(flt3)})
            s.snapshot(f"02_final_256mb_{cpu}")

        verdict, all_faults = s.verdict()
        verdict = panel_step_verdict(verdict, opened, finder)
        report = s.save_report({"id": tid, "steps": steps_log, "verdict": verdict})
        return {
            "id": tid,
            "name": f"High-RAM Multi-CPU Torture (256 MB, PPC {cpu})",
            "ram_mb": 256,
            "cpu": cpu,
            "verdict": verdict,
            "fault_count": len(all_faults),
            "faults": format_fault_summary(all_faults),
            "steps": steps_log,
            "run_dir": str(s.run_dir),
            "report": str(report),
        }
    finally:
        s.close()


def run_stress_06_input_fuzz() -> dict[str, Any]:
    """STRESS-06: ADB Keyboard/Mouse Input Flood & Rapid App-Switching Fuzz (128 MB, 601)."""
    cfg = StressEnvConfig(run_name="STRESS_06_input_fuzz", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-06", "name": "ADB Input & Event Flood Fuzz", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # Launch GXSlidemaster first
        ev_i = len(s.events)
        for kw, w in [(None, 3.0), ("mac os 8", 3.0), ("gx", 14.0)]:
            if kw is not None:
                s.press_keys(kw)
                s.drain(0.8, handle_llnub=True)
            s.cmd_key("o")
            s.drain(w, handle_llnub=True)
        v, flt = s.verdict(ev_i)
        steps_log.append({"step": "Launch_GXSlidemaster", "verdict": v, "faults": format_fault_summary(flt)})
        s.snapshot("01_gx_ready")

        # Rapid ADB keyboard + mouse click/drag fuzz burst across GXSlidemaster slides & menus
        if s.verdict()[0] == "SURVIVED":
            ev_i = len(s.events)
            for k in ["Right", "Right", "Right", "Left", "Down", "Up", "space", "Return", "Escape"] * 3:
                xdo(cfg.display, "key", k)
                time.sleep(0.08)
                s.drain(0.08, handle_llnub=True)
                if s.verdict(ev_i)[0] != "SURVIVED":
                    break
            # Rapidly click across GXSlidemaster menu bar (Go, Options, Debug) and drag title bar
            if s.verdict(ev_i)[0] == "SURVIVED":
                for mx in (122, 165, 222, 55, 90, 22):
                    s.move_to(mx, 10, step=8)
                    xdo(cfg.display, "mousedown", "1")
                    s.drain(0.25, handle_llnub=True)
                    xdo(cfg.display, "mouseup", "1")
                    s.drain(0.25, handle_llnub=True)
                    if s.verdict(ev_i)[0] != "SURVIVED":
                        break
            # Rapid Cmd+Q -> re-open -> Cmd+H / Cmd+M / Cmd+W key chord burst
            if s.verdict(ev_i)[0] == "SURVIVED":
                for ch in ("n", "f", "i", "w", "q"):
                    s.cmd_key(ch)
                    s.drain(1.2, handle_llnub=True)
                    if s.verdict(ev_i)[0] != "SURVIVED":
                        break
            v2, flt2 = s.verdict(ev_i)
            steps_log.append({"step": "ADB_Key_Menu_Chord_Fuzz", "verdict": v2, "faults": format_fault_summary(flt2)})
            s.snapshot("02_after_fuzz")

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-06", "steps": steps_log})
        return {
            "id": "STRESS-06",
            "name": "ADB Keyboard/Mouse Flood & App-Switching Fuzz (128 MB, 601)",
            "ram_mb": 128,
            "cpu": "601",
            "verdict": verdict,
            "fault_count": len(all_faults),
            "faults": format_fault_summary(all_faults),
            "steps": steps_log,
            "run_dir": str(s.run_dir),
            "report": str(report),
        }
    finally:
        s.close()


TESTS = {
    "1": [run_stress_01_concurrent_apps],
    "2": [run_stress_02_menu_window_storm],
    "3": [run_stress_03_hfs_copy_thrash],
    "4": [run_stress_04_low_ram_32mb],
    "5": [lambda: run_stress_05_high_ram_cpu("604e"), lambda: run_stress_05_high_ram_cpu("750")],
    "6": [run_stress_06_input_fuzz],
}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tests", default="all", help="Comma-separated test IDs (1..6) or 'all'")
    ap.add_argument("--out", default="", help="Optional path to write summary JSON")
    add_common_stress_args(ap)
    args = ap.parse_args()
    apply_common_stress_args(args)

    selected = list(TESTS.keys()) if args.tests == "all" else [t.strip() for t in args.tests.split(",") if t.strip()]
    results = []
    for tid in selected:
        for fn in TESTS[tid]:
            res = fn()
            results.append(res)
            print(
                f"[{res['id']:<14s}] verdict={res['verdict']:<18s} faults={res.get('fault_count', 0)} "
                f"({res['name']})",
                flush=True,
            )
            for f in res.get("faults", []):
                detail = f.get("debug_msg") or f.get("exception_044d") or ""
                print(f"    -> {f['type_hex']} t={f['t_sec']}s {detail}", flush=True)

    out_path = Path(args.out) if args.out else (DEFAULT_ENV_ROOT / "runs" / f"stress_summary_{args.tests.replace(',', '_')}.json")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(f"\n[SAVED] {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
