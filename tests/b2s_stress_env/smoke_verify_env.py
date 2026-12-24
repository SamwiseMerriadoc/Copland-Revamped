#!/usr/bin/env python3
"""
smoke_verify_env.py — Executable smoke verification for the isolated Beta B2-S test environment.

Runs two clean, isolated boots:
  1. 128 MB RAM (`pm7500`, 601): Desktop boot -> Apple -> About This Macintosh ->
     launch StartupOpenTptATBC -> launch Sounds & Monitors (needs a golden that has it, --golden-img). Asserts 0 faults.
  2. 256 MB RAM (`pm7500`, 601): Desktop boot check. Asserts 0 faults.

Exits 0 only if all assertions pass (Rule 14).
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from copland_stress_env import (  # noqa: E402
    CoplandStressSession,
    StressEnvConfig,
    about_window_filled,
    add_common_stress_args,
    apply_common_stress_args,
)
from run_b2s_standardized_stress import panel_step_verdict  # noqa: E402

# "About This Macintosh" stops at this assert of Apple's own code and is all right after Continue
# (documentation/research/findings/About_This_Macintosh_Options_2026-12-19.md). Known to this script only: the
# global KNOWN_BENIGN_PRINTF would change what the other suites count.
SMOKE_KNOWN_ASSERT = (r'"txto".*"textObjectListH != 0".*"NIL_TEXT_OBJECT_LIST"'
                      r'.*:TextObjectUtilitiesBlue\.c"; Line 172 ')


def mark_smoke_known(events: list) -> None:
    """Mark the one known message; it stays in the record and is not counted. Every other assert still counts."""
    for e in events:
        if e.get("type_hex") == "0x0451" and re.search(SMOKE_KNOWN_ASSERT, e.get("msg") or "", re.S):
            e["known_benign"] = "smoke-About-txto-NIL_TEXT_OBJECT_LIST"


def run_128mb_smoke() -> bool:
    # every 0x0451 is answered with Continue (and recorded), or the program that sent it waits for ever
    cfg = StressEnvConfig(run_name="smoke_128mb_apps", ram_mb=128, cpu="601", auto_continue_llnub=True)
    sess = CoplandStressSession(cfg)
    try:
        if not sess.start_and_boot_desktop():
            print("[FAIL] 128 MB desktop boot failed")
            return False
        boot_verdict, boot_faults = sess.verdict()
        shot_desk = sess.snapshot("01_desktop_128mb")
        print(f"[128MB BOOT] verdict={boot_verdict} faults={len(boot_faults)} shot={shot_desk.name}")
        if boot_verdict != "SURVIVED":
            sess.save_report({"stage": "boot"})
            return False

        # Open Apple -> About This Macintosh
        ev_i = len(sess.events)
        sess.drag_menu(22, 10, 22, 30)
        sess.drain(5.0, handle_llnub=True)
        for attempt in range(3):   # the figures come after the answered assert
            shot_about = sess.snapshot("02_about_128mb")
            filled = about_window_filled(shot_about)
            if filled:
                break
            sess.drain(5.0, handle_llnub=True)
        mark_smoke_known(sess.events)
        about_v, about_f = sess.verdict(ev_i)
        if about_v == "SURVIVED" and not filled:
            about_v = "ABOUT_WINDOW_EMPTY"
        print(f"[128MB ABOUT] verdict={about_v} faults={len(about_f)} shot={shot_about.name}")
        # Close About window with Cmd+W
        sess.cmd_key("w")
        sess.drain(1.5, handle_llnub=True)

        # Open Copland HD -> Mac OS 8 Applications -> StartupOpenTptATBC
        ev_i = len(sess.events)
        finder = sess.bring_finder_to_front()
        if finder:
            for idx, kw in enumerate([None, "mac os 8", "sta"]):
                if kw is not None:
                    sess.press_keys(kw)
                    sess.drain(1.0, handle_llnub=True)
                sess.cmd_key("o")
                sess.drain(12.0 if idx == 2 else 3.5, handle_llnub=True)
        shot_atbc = sess.snapshot("03_StartupOpenTptATBC_128mb")
        mark_smoke_known(sess.events)
        atbc_v, atbc_f = sess.verdict(ev_i)
        if atbc_v == "SURVIVED" and not finder:
            atbc_v = "FINDER_NOT_IN_FRONT"
        print(f"[128MB ATBC] verdict={atbc_v} faults={len(atbc_f)} shot={shot_atbc.name}")

        # Open "Sounds & Monitors" (Copland HD's window is behind "Mac OS 8 Applications")
        ev_i = len(sess.events)
        finder = sess.bring_finder_to_front()  # StartupOpenTptATBC may have taken the front
        opened = False
        if finder:
            sess.cmd_key("w")
            sess.drain(1.5, handle_llnub=True)
            opened = sess.open_sounds_monitors(hd_window_open=True, wait=18.0)
        shot_mon = sess.snapshot("04_SoundsMonitors_128mb")
        mark_smoke_known(sess.events)
        mon_v, mon_f = sess.verdict(ev_i)
        mon_v = panel_step_verdict(mon_v, opened, finder)
        print(f"[128MB MONITORS] verdict={mon_v} faults={len(mon_f)} shot={shot_mon.name}")

        mark_smoke_known(sess.events)
        results = (boot_verdict, about_v, atbc_v, mon_v)
        report = sess.save_report({
            "verdict": next((v for v in results if v != "SURVIVED"), "SURVIVED"),
            "stages": {
                "boot": boot_verdict,
                "about": about_v,
                "StartupOpenTptATBC": atbc_v,
                "SoundsMonitors": mon_v,
            }
        })
        print(f"[REPORT] {report}")
        return all(v == "SURVIVED" for v in results)
    finally:
        sess.close()


def run_256mb_smoke() -> bool:
    cfg = StressEnvConfig(run_name="smoke_256mb_boot", ram_mb=256, cpu="601")
    sess = CoplandStressSession(cfg)
    try:
        if not sess.start_and_boot_desktop():
            print("[FAIL] 256 MB desktop boot failed")
            return False
        verdict, faults = sess.verdict()
        shot = sess.snapshot("01_desktop_256mb")
        report = sess.save_report({"stage": "boot_256mb"})
        print(f"[256MB BOOT] verdict={verdict} faults={len(faults)} shot={shot.name} report={report}")
        return verdict == "SURVIVED"
    finally:
        sess.close()


def main() -> int:
    ap = argparse.ArgumentParser(description="Smoke verification of the stress environment.")
    add_common_stress_args(ap)
    apply_common_stress_args(ap.parse_args())
    ok_128 = run_128mb_smoke()
    ok_256 = run_256mb_smoke()
    if ok_128 and ok_256:
        print("\n[PASS] Beta B2-S clean stress environment smoke verification PASSED (128 MB + 256 MB).")
        return 0
    print("\n[FAIL] Beta B2-S clean stress environment smoke verification FAILED.")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
