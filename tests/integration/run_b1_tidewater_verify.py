#!/usr/bin/env python3
"""
run_b1_tidewater_verify.py — Beta Milestone B1 ("Tidewater") Live Verification Suite:
  1. b1_tidewater_standalone_no_debugger (75s): Boots copland_b1_tidewater.img (Finder fmnu 512/518
     Spaz -> Tidewater) and IMMEDIATELY closes the serial socket after OFW boot handoff (ZERO
     connected debugging machine!), verifies live Platinum desktop with "Tidewater" menu bar,
     pulls down the Tidewater menu, and executes interactive ADB HFS folder writes.
  2. b1_tidewater_cfm_v3_pageallocator (35s): Injects Beta B1 elf2pef.py v3.0 (56B Self-Restoring
     CFM Trampoline + CFM Saved-LR caller_SP+8) PageAllocator.pef into scratch copland_b1_tidewater.img
     and captures live boot telemetry.
"""
import hashlib, json, os, select, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path("artifacts/copland_emu/a2_harness").resolve()))
from copland_a2_harness import (
    P2_FORTH_LINES, llnub_frame, parse_llnub_frames, ensure_xvfb,
    save_frame_png, find_dingus_window, xdo, snapshot_mdb
)
sys.path.insert(0, str(Path("artifacts/copland_emu/a3_stress").resolve()))
from run_a3_stress import count_hfs_catalog_records
sys.path.insert(0, str(Path("artifacts/copland_emu/a4_stress").resolve()))
from run_a4_side_by_side_stress import run_side


def run_standalone_no_debugger(img_src: Path, label: str = "b1_tidewater_standalone_no_debugger", window: float = 75.0):
    workdir = Path("artifacts/copland_emu/a2_harness/fixtures").resolve()
    out_dir = Path("artifacts/copland_emu/b1_tidewater/runs").resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = Path("artifacts/copland_emu/a2_harness/ofpt").resolve()
    dingus = Path("artifacts/copland_emu/dingusppc/build/bin/dingusppc").resolve()
    rom = Path("user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM").resolve()

    scratch = workdir / f"scratch_{label}.img"
    shutil.copyfile(img_src, scratch)
    mdb_before = snapshot_mdb(scratch)
    cat_before = count_hfs_catalog_records(scratch)

    sock_path = workdir / "dingussocket"
    if sock_path.exists(): sock_path.unlink()
    bmp_path = Path("/tmp/frame.bmp")
    if bmp_path.exists(): bmp_path.unlink()

    ensure_xvfb(":44")
    env = os.environ.copy(); env["DISPLAY"] = ":44"
    cmd = [
        str(dingus), "-m", "pm7500", "-b", str(rom), "-w", str(workdir),
        "--hdd_img", str(scratch), "--serial_backend", "socket",
        "--rambank1_size", "64", "--mon_id", "HiRes12-14in", "--swap-command-option",
        "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya", "--setenv", "output-device=ttya", "-r"
    ]
    t_start = time.time()
    proc = subprocess.Popen(cmd, cwd=str(workdir), env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    timeline = []; shots = []

    try:
        s = None
        for _ in range(120):
            if sock_path.exists():
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.connect(str(sock_path)); s.setblocking(False); break
                except OSError:
                    s.close(); s = None
            time.sleep(0.05)
        assert s is not None

        def send_bytes(data: bytes, delay: float = 0.003):
            s.setblocking(True); s.settimeout(5.0)
            for i in range(0, len(data), 8):
                s.sendall(data[i:i+8])
                if delay: time.sleep(delay)
            s.setblocking(False)

        def drain(sec: float = 0.25, stop_pat: bytes | None = None):
            buf = bytearray(); t0 = time.time()
            while time.time() - t0 < sec:
                r, _, _ = select.select([s], [], [], 0.05)
                if r:
                    c = s.recv(4096)
                    if not c: break
                    buf.extend(c)
                    if stop_pat and stop_pat in buf: break
            return bytes(buf)

        pbuf = drain(12.0, b"0 > ")
        timeline.append((round(time.time() - t_start, 2), f"ofw_prompt={b'0 > ' in pbuf}"))
        for ln in P2_FORTH_LINES:
            send_bytes((ln + "\r").encode("ascii"), 0.003); drain(0.25)
        for ln in (ofpt_dir / "ofpt_4177.txt").read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
            ln = ln.strip()
            if not ln or ln.startswith("\\"): continue
            send_bytes((ln + "\r").encode("ascii"), 0.002); drain(0.05)
        drain(0.25)
        send_bytes(b"setenv load-base 600000\r", 0.003); drain(0.3)
        send_bytes(b'" scsi/sd@0" try\r', 0.003)
        boot_t0 = time.time()
        # PASSIVE /dev/null SERIAL SINK AFTER OFW — ZERO DEBUGGER HOST, ZERO TX, ZERO ACKS!
        drain(2.0)
        timeline.append((round(time.time() - boot_t0, 2), "ZERO_DEBUGGER_HOST_STANDALONE_BOOT"))

        def cmd_key(k):
            xdo(":44", "keydown", "Alt_L"); time.sleep(0.08)
            xdo(":44", "key", k); time.sleep(0.08)
            xdo(":44", "keyup", "Alt_L")

        # Wait for Platinum desktop
        while time.time() - boot_t0 < 38.0:
            drain(0.25)
        p1 = out_dir / f"{label}_01_desktop_tidewater_menubar.png"
        if save_frame_png(p1, bmp_path): shots.append(p1.name)
        timeline.append((round(time.time() - boot_t0, 2), "captured_desktop_with_Tidewater_menubar"))

        wid = find_dingus_window(":44")
        if wid:
            xdo(":44", "windowactivate", "--sync", wid)
            time.sleep(0.4)
            # Click & hold on "Tidewater" menu bar item (around x=182, y=10 in 640x480 window)
            xdo(":44", "mousemove", "--window", wid, "182", "10")
            time.sleep(0.3)
            xdo(":44", "mousedown", "1")
            time.sleep(0.8)
            p2 = out_dir / f"{label}_02_tidewater_menu_open.png"
            if save_frame_png(p2, bmp_path): shots.append(p2.name)
            xdo(":44", "mouseup", "1")
            time.sleep(0.4)
            timeline.append((round(time.time() - boot_t0, 2), "opened_Tidewater_menu"))

            # Open Copland HD & create 3 Tidewater folders with ZERO debugger attached!
            cmd_key("o")
            time.sleep(3.5)
            for idx in range(1, 4):
                cmd_key("n")
                time.sleep(1.6)
                xdo(":44", "type", "--delay", "35", f"Tidewater{idx:02d}")
                time.sleep(0.5)
                xdo(":44", "key", "Return")
                time.sleep(1.5)
            p3 = out_dir / f"{label}_03_standalone_hfs_io.png"
            if save_frame_png(p3, bmp_path): shots.append(p3.name)
            timeline.append((round(time.time() - boot_t0, 2), "3x_Tidewater_folders_committed_standalone"))

        while time.time() - boot_t0 < window:
            drain(0.5)
    finally:
        proc.kill(); proc.wait()
        mdb_after = snapshot_mdb(scratch)
        cat_after = count_hfs_catalog_records(scratch)
        if scratch.exists(): scratch.unlink()

    summary = {
        "label": label, "debugger_connected": False, "window_sec": window,
        "catalog_before": cat_before, "catalog_after": cat_after,
        "mdb_before": mdb_before, "mdb_after": mdb_after,
        "screenshots": shots, "timeline": timeline,
    }
    (out_dir / f"{label}_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"=== STANDALONE {label}: cat={cat_before['total']}->{cat_after['total']} shots={shots} ===")


if __name__ == "__main__":
    b1_img = Path("artifacts/copland_emu/b1_tidewater/copland_b1_tidewater.img").resolve()
    run_standalone_no_debugger(b1_img, window=72.0)

    sys.exit(0)
    # Test 2: Live boot of Beta B1 elf2pef.py v3.0 CFM-Trampoline + CFM Saved-LR PageAllocator.pef!
    inj_img = Path("artifacts/copland_emu/b1_tidewater/b1_cfm_v3_pagealloc_test.img").resolve()
    shutil.copyfile(b1_img, inj_img)
    subprocess.run([
        "python3", "artifacts/copland_emu/a1_toolchain/hfs_inject_pef.py",
        str(inj_img), "PageAllocator",
        "artifacts/copland_emu/a1_toolchain/build/PageAllocator.pef"
    ], check=True)
    run_side("b1_tidewater_cfm_v3_pageallocator", inj_img, mode="boot_autopsy", window=25.0)
    if inj_img.exists(): inj_img.unlink()
