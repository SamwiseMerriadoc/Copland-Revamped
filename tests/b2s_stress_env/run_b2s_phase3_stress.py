#!/usr/bin/env python3
"""
run_b2s_phase3_stress.py — Phase 3 Deep Torture Adversarial Suite (Hunt for F-05).

Executes on top of the F-01 + F-02 + F-04 verified Beta B2-S golden image
(copland_b2s_256mb_ram256_tm_qd_copy_wmfix.img):
  STRESS-11: Actual QuickDraw GX Print-to-PDD (GXSlidemaster -> Page Setup + Cmd+P -> Spool PDD)
  STRESS-12: Trash-with-Files, Nested Folders & Real HFS Deletion / Empty Trash Torture
  STRESS-13: Control Panels, Sound Manager Alert Storm & Full Apple Menu Sweep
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
    hfs_catalog_summary,
    xdo,
)
from run_b2s_standardized_stress import format_fault_summary, target_verdict  # noqa: E402


def _click_at(s: CoplandStressSession, x: int, y: int, wait: float = 1.2) -> None:
    s.move_to(x, y)
    xdo(s.cfg.display, "click", "1")
    s.drain(wait, handle_llnub=True)


def _dblclick_at(s: CoplandStressSession, x: int, y: int, wait: float = 2.5) -> None:
    s.move_to(x, y)
    xdo(s.cfg.display, "click", "--repeat", "2", "--delay", "120", "1")
    s.drain(wait, handle_llnub=True)


def run_stress_11_gx_print_to_pdd() -> dict[str, Any]:
    """STRESS-11: Launch GXSlidemaster directly, invoke File->Page Setup & Cmd+P Print-to-PDD."""
    cfg = StressEnvConfig(run_name="STRESS_11_gx_print_to_pdd", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-11", "name": "QuickDraw GX Print-to-PDD Torture", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> Mac OS 8 Applications -> Launch GXSlidemaster directly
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
        s.snapshot("01_gx_foreground")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Launch_GXSlidemaster_Foreground", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Open File -> Page Setup... (File menu x=52, y=10 -> drag down to ~y=118)
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            s.drag_menu(52, 10, 52, 118, hold_sec=0.6)
            s.drain(5.0, handle_llnub=True)
            s.snapshot("02_page_setup_dialog")
            xdo(cfg.display, "key", "Return")
            s.drain(3.0, handle_llnub=True)
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "GX_Page_Setup_Dialog", "verdict": v, "faults": format_fault_summary(flt)})

        # 3. Trigger Cmd+P (QuickDraw GX Print Dialog) -> press Return to spool to PDDMaker GX -> save PDD!
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            s.cmd_key("p")
            s.drain(6.0, handle_llnub=True)
            s.snapshot("03_gx_print_dialog")
            if s.verdict(ev_i, fb_i)[0] == "SURVIVED":
                xdo(cfg.display, "key", "Return")
                s.drain(6.0, handle_llnub=True)
                s.snapshot("04_after_print_return")
            if s.verdict(ev_i, fb_i)[0] == "SURVIVED":
                # If Save PDD file dialog appeared, type filename and press Return
                s.press_keys("testpdd")
                xdo(cfg.display, "key", "Return")
                s.drain(8.0, handle_llnub=True)
                s.snapshot("05_after_pdd_spool")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "GX_Print_Spool_PDD", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-11", "steps": steps_log})
        return {
            "id": "STRESS-11",
            "name": "QuickDraw GX Print-to-PDD Torture (128 MB, 601)",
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


def run_stress_12_trash_files_hfs_delete() -> dict[str, Any]:
    """STRESS-12: Create folders + duplicate real files, move them to the Trash, open Trash & Empty Trash.

    2026-11-30 fix: duplicating the open "System Log File" raises Copland's "couldn't be read ...
    access privileges" Stop/Continue alert, which swallowed every later keystroke, so nothing was
    ever trashed (the closing Return pressed "Continue"). The real-file payload is now a duplicate
    of the "Mac OS 8 Applications" folder (three applications with data and resource forks), and
    the result is checked in the guest's HFS catalog: the trashed names must be gone, and the MDB
    next-CNID counter must have advanced (items really were created) while the file/folder counts
    return to the golden image's values.
    """
    cfg = StressEnvConfig(run_name="STRESS_12_trash_files_hfs_delete", ram_mb=128, cpu="601", keep_scratch=True)
    s = CoplandStressSession(cfg)
    steps_log = []
    trash_names = ["del0", "del1", "del2", "Mac OS 8 Applications copy"]
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-12", "name": "Trash-with-Files & HFS Deletion Torture", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD; create 3 folders and trash each one while it is still selected;
        #    duplicate the Mac OS 8 Applications folder and trash the selected copy. (Re-selecting
        #    items later by type-select proved unreliable on pmg3dt and once selected Mac OS Folder.)
        ev_i, fb_i = len(s.events), len(s.fb_faults)

        def cmd_delete() -> None:
            xdo(cfg.display, "keydown", "Alt_L")
            xdo(cfg.display, "key", "BackSpace")
            xdo(cfg.display, "keyup", "Alt_L")
            s.drain(2.5, handle_llnub=True)

        s.open_by_name("copland", 4.0)
        for i in range(3):
            s.cmd_key("n")
            s.drain(1.6, handle_llnub=True)
            s.press_keys(f"del{i}")
            xdo(cfg.display, "key", "Return")
            s.drain(1.2, handle_llnub=True)
            if i == 2:
                s.snapshot("01_created_folder_del2")
            cmd_delete()
        s.press_keys("mac os 8 applications")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("d")
        s.drain(20.0, handle_llnub=True)
        s.snapshot("02_duplicated_app_folder")
        cmd_delete()
        s.snapshot("03_items_moved_to_trash")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Create_Duplicate_And_Trash_Items", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Close the HD window, open the Trash, then Outer Banks (Special) -> Empty Trash... + confirm
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            s.cmd_key("w")
            s.drain(1.5, handle_llnub=True)
            s.open_by_name("trash", 4.0)
            s.snapshot("04_trash_window_open")
            s.menu_select(190, 32)          # Outer Banks: Empty Trash... (y~32); Eject Disk is y~56
            s.drain(3.0, handle_llnub=True)
            s.snapshot("05_empty_trash_confirm")
            xdo(cfg.display, "key", "Return")
            s.drain(15.0, handle_llnub=True)
            s.snapshot("06_after_empty_trash")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "Open_And_Empty_Trash", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
    finally:
        s.close()

    try:
        golden = hfs_catalog_summary(cfg.golden_img)
        after = hfs_catalog_summary(s.scratch_img)
        leftovers = [p for p in after["paths"] if p.split(":")[-1] in trash_names]
        evidence = {
            "golden": {k: golden[k] for k in ("next_cnid", "file_count", "dir_count", "free_blocks")},
            "after": {k: after[k] for k in ("next_cnid", "file_count", "dir_count", "free_blocks", "write_count")},
            "cnids_consumed": after["next_cnid"] - golden["next_cnid"],
            "leftover_paths": leftovers,
            "catalog_error": after.get("catalog_error"),
        }
    finally:
        if s.scratch_img.exists():
            s.scratch_img.unlink()
    # >= 3 folders + the duplicated folder and its 3 applications = 7 new catalog IDs
    evidence["target_exercised"] = bool(evidence["cnids_consumed"] >= 7 and not leftovers
                                        and not evidence["catalog_error"])
    verdict = target_verdict(verdict, evidence["target_exercised"])
    report = s.save_report({"id": "STRESS-12", "steps": steps_log, "evidence": evidence, "verdict": verdict})
    return {
        "id": "STRESS-12",
        "name": "Trash-with-Files & HFS Deletion Torture (128 MB, 601)",
        "ram_mb": 128,
        "cpu": "601",
        "verdict": verdict,
        "fault_count": len(all_faults),
        "faults": format_fault_summary(all_faults),
        "steps": steps_log,
        "evidence": evidence,
        "run_dir": str(s.run_dir),
        "report": str(report),
    }


def run_stress_13_control_panels_sound_applemenu() -> dict[str, Any]:
    """STRESS-13: Sweep Mac OS Folder -> Control Panels & Apple Menu Items + Sound alert storm."""
    cfg = StressEnvConfig(run_name="STRESS_13_control_panels_sound_sweep", ram_mb=128, cpu="601")
    s = CoplandStressSession(cfg)
    steps_log = []
    try:
        if not s.start_and_boot_desktop():
            return {"id": "STRESS-13", "name": "Control Panels, Sound & Apple Menu Sweep", "verdict": "BOOT_FAILED", "faults": []}
        s.snapshot("00_desktop")

        # 1. Open Copland HD -> Mac OS Folder -> Control Panels (inspect & launch items)
        ev_i, fb_i = len(s.events), len(s.fb_faults)
        s.cmd_key("o")
        s.drain(3.5, handle_llnub=True)
        s.press_keys("mac os f")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(4.0, handle_llnub=True)
        s.snapshot("01_macos_folder_open")
        s.press_keys("control")
        s.drain(0.8, handle_llnub=True)
        s.cmd_key("o")
        s.drain(4.0, handle_llnub=True)
        s.snapshot("02_control_panels_open")
        v, flt = s.verdict(ev_i, fb_i)
        steps_log.append({"step": "Open_MacOSFolder_ControlPanels", "verdict": v, "faults": format_fault_summary(flt)})

        # 2. Sweep Apple Menu items (y=52, 70, 88, 106, 124, 142, 160) & trigger Sound alert beeps
        if s.verdict()[0] == "SURVIVED":
            ev_i, fb_i = len(s.events), len(s.fb_faults)
            for ay in (52, 70, 88, 106, 124, 142, 160):
                s.drag_menu(22, 10, 22, ay, hold_sec=0.5)
                s.drain(4.5, handle_llnub=True)
                # Press Escape / Cmd+. to trigger Sound Manager alert beep or dismiss modal
                xdo(cfg.display, "key", "Escape")
                s.drain(1.0, handle_llnub=True)
                if s.verdict(ev_i, fb_i)[0] != "SURVIVED":
                    break
            s.snapshot("03_after_apple_menu_sound_sweep")
            v, flt = s.verdict(ev_i, fb_i)
            steps_log.append({"step": "AppleMenu_And_Sound_Sweep", "verdict": v, "faults": format_fault_summary(flt)})

        verdict, all_faults = s.verdict()
        report = s.save_report({"id": "STRESS-13", "steps": steps_log})
        return {
            "id": "STRESS-13",
            "name": "Control Panels, Sound & Apple Menu Sweep (128 MB, 601)",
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
    ap = argparse.ArgumentParser(description="Run Beta B2-S Phase 3 deep torture suite (STRESS-11..13).")
    ap.add_argument("--tests", default="11,12,13", help="Comma-separated test numbers (11,12,13)")
    add_common_stress_args(ap)
    args = ap.parse_args()
    apply_common_stress_args(args)
    wanted = {int(x.strip()) for x in args.tests.split(",") if x.strip()}

    dispatch = {
        11: run_stress_11_gx_print_to_pdd,
        12: run_stress_12_trash_files_hfs_delete,
        13: run_stress_13_control_panels_sound_applemenu,
    }
    results = []
    for num in sorted(wanted):
        if num in dispatch:
            r = dispatch[num]()
            results.append(r)
            print(f"[{r['id']:13s}] verdict={r['verdict']:18s} faults={len(r.get('faults', []))} ({r['name']})", flush=True)
            if "evidence" in r:
                print(f"    target_exercised={r['evidence'].get('target_exercised')} evidence={json.dumps({k: v for k, v in r['evidence'].items() if k != 'dialogs'})}", flush=True)
            for flt in r.get("faults", []):
                print(f"    -> {flt}", flush=True)

    tag = "_".join(str(n) for n in sorted(wanted))
    out = DEFAULT_ENV_ROOT / "runs" / f"stress_phase3_summary_{tag}.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(f"\n[SAVED] {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
