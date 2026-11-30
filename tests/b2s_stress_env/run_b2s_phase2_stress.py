#!/usr/bin/env python3
"""
run_b2s_phase2_stress.py — Phase 2 Adversarial Subsystem Stress Suite for Copland D11E4.

Targets 4 previously untested subsystems on top of the F-01/F-02-patched Beta B2-S golden image:
  STRESS-07: Display Color-Depth & Mode Switching Torture (MonitorsCP + GXSlidemaster)
  STRESS-08: QuickDraw GX Printing (PDDMaker GX) & Print/Page-Setup Dialog Storm
  STRESS-09: Finder File Lifecycle (New Folder, Alias Cmd+M, Live Find Cmd+F, Trash/Empty Trash)
  STRESS-10: Open Transport / AppleTalk & Multi-Control-Panel Concurrency Torture
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from copland_stress_env import (  # noqa: E402
    DEFAULT_ENV_ROOT,
    CoplandStressSession,
    StressEnvConfig,
    add_common_stress_args,
    apply_common_stress_args,
    xdo,
)
from run_b2s_standardized_stress import format_fault_summary  # noqa: E402


def _click_at(s: CoplandStressSession, x: int, y: int, wait: float = 1.2) -> None:
    s.move_to(x, y)
    xdo(s.cfg.display, "click", "1")
    s.drain(wait, handle_llnub=True)


def _dblclick_at(s: CoplandStressSession, x: int, y: int, wait: float = 2.5) -> None:
    s.move_to(x, y)
    xdo(s.cfg.display, "click", "--repeat", "2", "--delay", "120", "1")
    s.drain(wait, handle_llnub=True)


def run_stress_07_display_depth_torture() -> dict[str, Any]:
    """STRESS-07: Rapid color-depth switching (256/Thousands/Millions/Grays) + Options while GXSlidemaster runs."""
    cfg = StressEnvConfig(run_name="STRESS_07_display_depth_torture", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-07", "name": "Display Depth & Mode Switching Torture", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> Mac OS 8 Applications -> Launch GXSlidemaster & MonitorsCP.ppc
        ev_i, fb_i = len(s.events), len(s.fb_faults)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        s.press_keys("mac os 8")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        s.press_keys("gx")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(12.0, handle_llnub=True)
        s.snapshot("01_gx_active")

        # Switch back to Finder (click desktop edge) and launch MonitorsCP.ppc
        _click_at(s, 610, 260, 1.2)
        s.press_keys("monitors")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(10.0, handle_llnub=True)
        s.snapshot("02_monitors_open")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Launch_GX_and_MonitorsCP", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Rapidly toggle Grays/Colors and 256/Thousands/Millions in Monitors CP window
        # Monitors CP coordinates (verified from 02_final_256mb_750.png):
        #   Grays radio: (116, 128), Colors radio: (116, 145)
        #   256 row: (190, 127), Thousands row: (190, 140), Millions row: (190, 152)
        #   Options... button: (294, 138)
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            for (x, y, w) in [
                (190, 127, 2.0),  # 256 Colors
                (116, 128, 2.0),  # Grays
                (190, 140, 2.0),  # Thousands
                (116, 145, 2.0),  # Colors
                (190, 152, 2.0),  # Millions
                (190, 127, 1.5),  # 256
                (190, 152, 2.0),  # Millions
                (294, 138, 3.0),  # Options...
            ]:
                _click_at(s, x, y, w)
                if s.verdict(ev_i, fb_i)[0] != "SURVIVED":
                    break
            xdo(cfg.display, "key", "Escape")
            s.drain(1.5, handle_llnub=True)
            s.snapshot("03_after_depth_storm")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "ColorDepth_And_Options_Storm", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-07", "steps": steps_log})
        return {
            "id": "STRESS-07",
            "name": "Display Color-Depth & Resolution Switching Torture (128 MB, 601)",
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


def run_stress_08_gx_print_pddmaker() -> dict[str, Any]:
    """STRESS-08: Open PDDMaker GX desktop printer + GXSlidemaster Page Setup / Print (Cmd+P) storm."""
    cfg = StressEnvConfig(run_name="STRESS_08_gx_print_pddmaker", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-08", "name": "QuickDraw GX Print & PDDMaker Storm", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Double-click PDDMaker GX desktop printer icon (top-right: ~598, 46)
        ev_i, fb_i = len(s.events), len(s.fb_faults)
        _dblclick_at(s, 598, 46, 5.0)
        s.snapshot("01_pddmaker_open")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Open_PDDMaker_GX", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Launch GXSlidemaster and hammer File->Page Setup + Cmd+P (Print)
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            _dblclick_at(s, 598, 112, 3.5)  # Copland HD
            s.press_keys("mac os 8")
            s.drain(0.8, handle_llnub=True)
            s.cmd_key("o")
            s.drain(3.5, handle_llnub=True)
            s.press_keys("gx")
            s.drain(0.8, handle_llnub=True)
            s.cmd_key("o")
            s.drain(12.0, handle_llnub=True)
            s.snapshot("02_gx_ready_for_print")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "Launch_GXSlidemaster", "verdict": v, "faults": format_fault_summary(flt)})

        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            # Trigger Cmd+P (Print) -> wait -> Return/Escape x2
            for cycle in range(2):
                s.cmd_key("p")
                s.drain(6.0, handle_llnub=True)
                s.snapshot(f"03_print_dialog_{cycle}")
                if s.verdict(ev_i, fb_i)[0] != "SURVIVED":
                    break
                xdo(cfg.display, "key", "Return" if cycle == 0 else "Escape")
                s.drain(5.0, handle_llnub=True)
                if s.verdict(ev_i, fb_i)[0] != "SURVIVED":
                    break
            s.snapshot("04_after_print_storm")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "GX_Print_Dialog_Storm", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-08", "steps": steps_log})
        return {
            "id": "STRESS-08",
            "name": "QuickDraw GX Printing (PDDMaker GX) & Print Dialog Storm (128 MB, 601)",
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


def run_stress_09_finder_lifecycle_trash() -> dict[str, Any]:
    """STRESS-09: New Folder + Make Alias (Cmd+M) + Live Find (Cmd+F) + Move to Trash & Empty Trash."""
    cfg = StressEnvConfig(run_name="STRESS_09_finder_lifecycle_trash", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-09", "name": "Finder Lifecycle, Alias, Find & Trash Torture", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> create 3 folders + 3 aliases (Cmd+M)
        ev_i, fb_i = len(s.events), len(s.fb_faults)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        for i in range(3):
            s.cmd_key("n")
            s.drain(1.4, handle_llnub=True)
            s.press_keys(f"z{i}")
            xdo(cfg.display, "key", "Return")
            s.drain(1.0, handle_llnub=True)
            s.cmd_key("m")  # Make Alias!
            s.drain(2.0, handle_llnub=True)
            if s.verdict(ev_i, fb_i)[0] != "SURVIVED":
                break
        s.snapshot("01_after_folders_aliases")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Create_Folders_And_Aliases_CmdM", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Trigger Live Find (Cmd+F) and run a live search for "QuickDraw"
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            s.cmd_key("f")
            s.drain(4.0, handle_llnub=True)
            s.press_keys("quickdraw")
            xdo(cfg.display, "key", "Return")
            s.drain(8.0, handle_llnub=True)
            s.snapshot("02_after_live_find")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "Live_Find_Search_QuickDraw", "verdict": v, "faults": format_fault_summary(flt)})

        # 3. Close Find, select alias z2, Move to Trash (Cmd+BackSpace) & Empty Trash (Outer Banks menu)
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            s.cmd_key("w")
            s.drain(1.5, handle_llnub=True)
            s.press_keys("z2")
            s.drain(0.8, handle_llnub=True)
            xdo(cfg.display, "keydown", "Alt_L")
            xdo(cfg.display, "key", "BackSpace")
            xdo(cfg.display, "keyup", "Alt_L")
            s.drain(2.5, handle_llnub=True)
            # Outer Banks (Special) menu at x=190, y=10 -> Empty Trash around y=48
            s.drag_menu(190, 10, 190, 48, hold_sec=0.5)
            s.drain(4.0, handle_llnub=True)
            xdo(cfg.display, "key", "Return")
            s.drain(4.0, handle_llnub=True)
            s.snapshot("03_after_trash_empty")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "Move_To_Trash_And_Empty", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-09", "steps": steps_log})
        return {
            "id": "STRESS-09",
            "name": "Finder File Lifecycle, Alias, Live Find & Trash Torture (128 MB, 601)",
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


def run_stress_10_ot_control_panels_storm() -> dict[str, Any]:
    """STRESS-10: Launch StartupOpenTptATBC + AppleTalk Setup + MonitorsCP + Chooser + About concurrently."""
    cfg = StressEnvConfig(run_name="STRESS_10_ot_control_panels_storm", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-10", "name": "Open Transport & Multi-Control-Panel Storm", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> Mac OS 8 Applications -> Launch StartupOpenTptATBC & MonitorsCP.ppc
        ev_i, fb_i = len(s.events), len(s.fb_faults)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        s.press_keys("mac os 8")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        s.press_keys("startup")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(8.0, handle_llnub=True)
        s.snapshot("01_after_StartupOpenTptATBC")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Launch_StartupOpenTptATBC", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Launch MonitorsCP.ppc + AppleTalk Setup + Chooser + About This Macintosh rapidly
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            s.press_keys("monitors")
            s.drain(0.8, handle_llnub=True)
            s.cmd_key("o")
            s.drain(8.0, handle_llnub=True)
            # Apple Menu -> AppleTalk Setup
            s.drag_menu(22, 10, 22, 116, hold_sec=0.6)
            s.drain(8.0, handle_llnub=True)
            s.snapshot("02_after_appletalk_monitors")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "Concurrent_Monitors_AppleTalk", "verdict": v, "faults": format_fault_summary(flt)})

        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            # Apple Menu -> Chooser
            s.drag_menu(22, 10, 22, 134, hold_sec=0.6)
            s.drain(8.0, handle_llnub=True)
            # Apple Menu -> About This Macintosh
            s.drag_menu(22, 10, 22, 28, hold_sec=0.6)
            s.drain(5.0, handle_llnub=True)
            s.snapshot("03_after_chooser_about")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "Concurrent_Chooser_About", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-10", "steps": steps_log})
        return {
            "id": "STRESS-10",
            "name": "Open Transport / AppleTalk & Multi-Control-Panel Concurrency Torture (128 MB, 601)",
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


def main() -> int:
    ap = argparse.ArgumentParser(description="Run Beta B2-S Phase 2 adversarial stress battery (STRESS-07..10).")
    ap.add_argument("--tests", default="7,8,9,10", help="Comma-separated test numbers (7,8,9,10)")
    add_common_stress_args(ap)
    args = ap.parse_args()
    apply_common_stress_args(args)
    wanted = {int(x.strip()) for x in args.tests.split(",") if x.strip()}

    dispatch = {
        7: run_stress_07_display_depth_torture,
        8: run_stress_08_gx_print_pddmaker,
        9: run_stress_09_finder_lifecycle_trash,
        10: run_stress_10_ot_control_panels_storm,
    }
    results = []
    for num in sorted(wanted):
        if num in dispatch:
            r = dispatch[num]()
            results.append(r)
            print(f"[{r['id']:13s}] verdict={r['verdict']:18s} faults={len(r.get('faults', []))} ({r['name']})", flush=True)
            for flt in r.get("faults", []):
                print(f"    -> {flt}", flush=True)

    tag = "_".join(str(n) for n in sorted(wanted))
    out = DEFAULT_ENV_ROOT / "runs" / f"stress_phase2_summary_{tag}.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(f"\n[SAVED] {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
