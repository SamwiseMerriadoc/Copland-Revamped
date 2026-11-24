#!/usr/bin/env python3
"""
smoke_verify_env.py — Executable smoke verification for the isolated Beta B2-S test environment.

Runs two clean, isolated boots:
  1. 128 MB RAM (`pm7500`, 601): Desktop boot -> Apple -> About This Macintosh ->
     launch StartupOpenTptATBC -> launch MonitorsCP.ppc. Asserts 0 faults.
  2. 256 MB RAM (`pm7500`, 601): Desktop boot check. Asserts 0 faults.

Exits 0 only if all assertions pass (Rule 14).
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from copland_stress_env import CoplandStressSession, StressEnvConfig  # noqa: E402


def run_128mb_smoke() -> bool:
    cfg = StressEnvConfig(run_name="smoke_128mb_apps", ram_mb=128, cpu="601")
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
        shot_about = sess.snapshot("02_about_128mb")
        about_v, about_f = sess.verdict(ev_i)
        print(f"[128MB ABOUT] verdict={about_v} faults={len(about_f)} shot={shot_about.name}")
        # Close About window with Cmd+W
        sess.cmd_key("w")
        sess.drain(1.5, handle_llnub=True)

        # Open Copland HD -> Mac OS 8 Applications -> StartupOpenTptATBC
        ev_i = len(sess.events)
        for idx, kw in enumerate([None, "mac os 8", "sta"]):
            if kw is not None:
                sess.press_keys(kw)
                sess.drain(1.0, handle_llnub=True)
            sess.cmd_key("o")
            sess.drain(12.0 if idx == 2 else 3.5, handle_llnub=True)
        shot_atbc = sess.snapshot("03_StartupOpenTptATBC_128mb")
        atbc_v, atbc_f = sess.verdict(ev_i)
        print(f"[128MB ATBC] verdict={atbc_v} faults={len(atbc_f)} shot={shot_atbc.name}")

        # Launch MonitorsCP.ppc from the same open Mac OS 8 Applications window
        ev_i = len(sess.events)
        sess.press_keys("mon")
        sess.drain(1.0, handle_llnub=True)
        sess.cmd_key("o")
        sess.drain(18.0, handle_llnub=True)
        shot_mon = sess.snapshot("04_MonitorsCP_128mb")
        mon_v, mon_f = sess.verdict(ev_i)
        print(f"[128MB MONITORS] verdict={mon_v} faults={len(mon_f)} shot={shot_mon.name}")

        report = sess.save_report({
            "stages": {
                "boot": boot_verdict,
                "about": about_v,
                "StartupOpenTptATBC": atbc_v,
                "MonitorsCP": mon_v,
            }
        })
        print(f"[REPORT] {report}")
        return all(v == "SURVIVED" for v in (boot_verdict, about_v, atbc_v, mon_v))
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
    ok_128 = run_128mb_smoke()
    ok_256 = run_256mb_smoke()
    if ok_128 and ok_256:
        print("\n[PASS] Beta B2-S clean stress environment smoke verification PASSED (128 MB + 256 MB).")
        return 0
    print("\n[FAIL] Beta B2-S clean stress environment smoke verification FAILED.")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
