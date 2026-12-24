#!/usr/bin/env python3
"""
run_b2s_gui_menu_app_audit.py — Live DingusPPC pm7500 Menu Bar & Native Application
Crash Inventory Harness for Copland D11E4 (copland_b2_outer_banks_winref_fix.img).

Uses window-scoped stepped `xdotool mousemove --window <wid>` (generating exact 1:1
SDL_MOUSEMOTION deltas without leaving the 640x480 window) and `xdotool key` for
deterministic ADB keyboard navigation.
"""
import argparse
import json
import os
import select
import shutil
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "artifacts/copland_emu/a2_harness"))
from copland_a2_harness import (  # noqa: E402
    P2_FORTH_LINES,
    ensure_xvfb,
    llnub_frame,
    parse_llnub_frames,
    save_frame_png,
    xdo,
)
sys.path.insert(0, str(ROOT / "artifacts/copland_emu/a4_stress"))
from run_a4_side_by_side_stress import decode_044d_exception  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "b2s_stress_env"))
from copland_stress_env import colour_strip_levels  # noqa: E402

OUT_DIR = ROOT / "artifacts/copland_emu/b2s_gui_crash_audit"
WORKDIR = ROOT / "artifacts/copland_emu/a2_harness/fixtures"
OFPT_DIR = ROOT / "artifacts/copland_emu/a2_harness/ofpt"
DINGUS = ROOT / "artifacts/copland_emu/dingusppc/build/bin/dingusppc"
ROM = ROOT / "user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM"
IMG_SRC = ROOT / "artifacts/copland_emu/b2_outer_banks/copland_b2_outer_banks_winref_fix.img"
DISPLAY = ":44"


def find_dingus_wid(display: str) -> str:
    env = os.environ.copy()
    env["DISPLAY"] = display
    r = subprocess.run(["xdotool", "search", "--name", "DingusPPC"], env=env, capture_output=True, text=True)
    wids = [w.strip() for w in r.stdout.splitlines() if w.strip()]
    return wids[-1] if wids else ""


def decode_0451(pay: bytes) -> str:
    if len(pay) >= 28:
        plen = pay[26]
        if 1 <= plen <= len(pay) - 27:
            txt = pay[27 : 27 + plen].decode("latin1", errors="replace").strip()
            if txt:
                return txt
    raw = pay[6:].decode("latin1", errors="replace")
    cleaned = "".join(ch if 32 <= ord(ch) <= 126 else " " for ch in raw)
    return " ".join(cleaned.split())


class LiveSession:
    def __init__(self, label: str):
        self.label = label
        self.scratch = WORKDIR / f"scratch_{label}.img"
        self.sock_path = WORKDIR / "dingussocket"
        self.bmp_path = Path("/tmp/frame.bmp")
        self.proc = None
        self.sock = None
        self.wid = ""
        self.cur_x = 15
        self.cur_y = 15
        self.llnub_buf = bytearray()
        self.events = []
        self.boot_t0 = 0.0

    def start_and_boot_desktop(self, desktop_wait: float = 40.0) -> bool:
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(IMG_SRC, self.scratch)
        if self.sock_path.exists():
            self.sock_path.unlink()
        if self.bmp_path.exists():
            self.bmp_path.unlink()

        ensure_xvfb(DISPLAY)
        env = os.environ.copy()
        env["DISPLAY"] = DISPLAY
        cmd = [
            str(DINGUS), "-m", "pm7500", "--cpu", "601", "-b", str(ROM), "-w", str(WORKDIR),
            "--hdd_img", str(self.scratch), "--serial_backend", "socket",
            "--rambank1_size", "64", "--mon_id", "HiRes12-14in", "--swap-command-option",
            "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
            "--setenv", "output-device=ttya", "-r",
        ]
        self.proc = subprocess.Popen(
            cmd, cwd=str(WORKDIR), env=env,
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )

        for _ in range(120):
            if self.sock_path.exists():
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.connect(str(self.sock_path))
                    s.setblocking(False)
                    self.sock = s
                    break
                except OSError:
                    time.sleep(0.05)
            time.sleep(0.05)
        if self.sock is None:
            return False

        pbuf = self.drain(12.0, stop_pat=b"0 > ", handle_llnub=False)
        if b"0 > " not in pbuf:
            return False

        for ln in P2_FORTH_LINES:
            self.send_bytes((ln + "\r").encode("ascii"), 0.003)
            self.drain(0.20, handle_llnub=False)
        for ln in (OFPT_DIR / "ofpt_4177.txt").read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
            ln = ln.strip()
            if not ln or ln.startswith("\\"):
                continue
            self.send_bytes((ln + "\r").encode("ascii"), 0.002)
            self.drain(0.04, handle_llnub=False)
        self.drain(0.20, handle_llnub=False)
        self.send_bytes(b"setenv load-base 600000\r", 0.003)
        self.drain(0.25, handle_llnub=False)
        self.send_bytes(b'" scsi/sd@0" try\r', 0.003)

        self.boot_t0 = time.time()
        self.drain(desktop_wait, handle_llnub=True)
        self.wid = find_dingus_wid(DISPLAY)
        if self.wid:
            xdo(DISPLAY, "windowactivate", "--sync", self.wid)
            # Align X11 cursor with Mac cursor start position (15, 15) inside DingusPPC window
            xdo(DISPLAY, "mousemove", "--window", self.wid, "15", "15")
            self.cur_x, self.cur_y = 15, 15
            self.drain(0.4, handle_llnub=True)
        return True

    def send_bytes(self, data: bytes, delay: float = 0.003) -> None:
        self.sock.setblocking(True)
        self.sock.settimeout(5.0)
        for i in range(0, len(data), 8):
            self.sock.sendall(data[i : i + 8])
            if delay:
                time.sleep(delay)
        self.sock.setblocking(False)

    def drain(self, sec: float = 0.5, stop_pat: bytes | None = None, handle_llnub: bool = True) -> bytes:
        buf = bytearray()
        t0 = time.time()
        while time.time() - t0 < sec:
            r, _, _ = select.select([self.sock], [], [], 0.05)
            if r:
                c = self.sock.recv(4096)
                if not c:
                    break
                buf.extend(c)
                if handle_llnub:
                    self.llnub_buf.extend(c)
                    for _hck, _dck, dlen, pay in parse_llnub_frames(self.llnub_buf):
                        if len(pay) < 4:
                            continue
                        seq, ptype = struct.unpack(">HH", pay[:4])
                        if ptype >= 0x03E8:
                            self.send_bytes(llnub_frame(seq, 0x0002), delay=0.0)
                        ev = {
                            "t": round(time.time() - self.boot_t0, 2),
                            "seq": seq,
                            "type_hex": f"0x{ptype:04x}",
                            "len": dlen,
                        }
                        if ptype == 0x0451:
                            ev["msg"] = decode_0451(pay)
                        elif ptype == 0x044D:
                            ev["decoded_044d"] = decode_044d_exception(pay)
                        if not (self.events and self.events[-1].get("seq") == seq and self.events[-1].get("type_hex") == ev["type_hex"]):
                            self.events.append(ev)
                if stop_pat and stop_pat in buf:
                    break
        return bytes(buf)

    def move_to(self, tx: int, ty: int, step: int = 4) -> None:
        """Move X11 cursor inside the 640x480 DingusPPC window in small 1:1 steps."""
        while self.cur_x != tx or self.cur_y != ty:
            dx = tx - self.cur_x
            dy = ty - self.cur_y
            sx = max(-step, min(step, dx))
            sy = max(-step, min(step, dy))
            self.cur_x += sx
            self.cur_y += sy
            xdo(DISPLAY, "mousemove", "--window", self.wid, str(self.cur_x), str(self.cur_y))
            time.sleep(0.012)

    def cmd_key(self, k: str) -> None:
        xdo(DISPLAY, "keydown", "Alt_L")
        time.sleep(0.07)
        xdo(DISPLAY, "key", k)
        time.sleep(0.07)
        xdo(DISPLAY, "keyup", "Alt_L")

    def press_keys(self, text: str) -> None:
        for ch in text:
            k = "space" if ch == " " else ch
            xdo(DISPLAY, "key", k)
            time.sleep(0.09)

    def snapshot(self, name: str) -> str:
        p = OUT_DIR / f"{name}.png"
        return p.name if save_frame_png(p, self.bmp_path) else ""

    def close(self) -> None:
        if self.sock:
            self.sock.close()
        if self.proc:
            self.proc.kill()
            self.proc.wait()
        if self.scratch.exists():
            self.scratch.unlink()


def classify_events(evs: list) -> tuple[str, list]:
    faults = []
    for e in evs:
        t = e["type_hex"]
        if t == "0x044d":  # 0x044c is TaskCreated, not an exception (PMD 2.1d13)
            faults.append(e)
        elif t == "0x0451":
            msg = e.get("msg", "")
            if any(k in msg for k in ("Assert", "Failed", "File ", "Debug", "Warning", "Error", "figm")):
                faults.append(e)
    if any(e["type_hex"] == "0x044d" for e in faults):
        return "TASK_EXCEPTION_CRASH", faults
    if any(e["type_hex"] == "0x0451" for e in faults):
        return "DEBUG_ASSERT_HALT", faults
    return "SURVIVED", []


def run_menubar_sweep() -> list:
    results = []
    menus = [
        ("Apple", 22, 10),
        ("File", 54, 10),
        ("Edit", 90, 10),
        ("View", 128, 10),
        ("Outer_Banks", 190, 10),
        ("Keyboard_Flag", 550, 10),
        ("Help", 584, 10),
        ("App_Switcher", 618, 10),
    ]
    sess = LiveSession("menubar_sweep")
    try:
        assert sess.start_and_boot_desktop(40.0), "Failed to reach desktop"
        for name, mx, my in menus:
            ev_before = len(sess.events)
            sess.move_to(mx, my)
            xdo(DISPLAY, "mousedown", "1")
            sess.drain(2.2, handle_llnub=True)
            shot = sess.snapshot(f"menu_{name}")
            xdo(DISPLAY, "mouseup", "1")
            sess.drain(1.0, handle_llnub=True)
            new_evs = sess.events[ev_before:]
            verdict, faults = classify_events(new_evs)
            results.append({
                "category": "Menu Bar Open",
                "target": name,
                "coords": [mx, my],
                "verdict": verdict,
                "new_events": new_evs,
                "faults": faults,
                "screenshot": shot,
            })
            print(f"[MENU {name:<14s}] verdict={verdict} faults={len(faults)} shot={shot}")
            for f in faults:
                print(f"    -> {f['type_hex']} t={f['t']}s {f.get('msg', f.get('decoded_044d', ''))}")
            if verdict != "SURVIVED":
                break
    finally:
        sess.close()

    # Interactive menu actions in isolated fresh-scratch boots
    actions = [
        ("Apple_About_This_Mac", "drag", (22, 10, 22, 30)),
        ("Apple_AppleTalk_Setup", "drag", (22, 10, 22, 52)),
        ("Apple_Chooser", "drag", (22, 10, 22, 70)),
        ("Edit_Show_Clipboard", "drag", (90, 10, 90, 134)),
        ("Help_Show_Balloons", "drag", (584, 10, 584, 30)),
        ("File_GetInfo_CoplandHD", "cmd", "i"),
        ("File_Find_CmdF", "cmd", "f"),
    ]
    for label, kind, arg in actions:
        s = LiveSession(f"action_{label}")
        try:
            assert s.start_and_boot_desktop(40.0), f"Desktop boot failed for {label}"
            ev_before = len(s.events)
            if kind == "drag":
                x1, y1, x2, y2 = arg
                s.move_to(x1, y1)
                xdo(DISPLAY, "mousedown", "1")
                s.drain(1.0, handle_llnub=True)
                s.move_to(x2, y2, step=3)
                s.drain(0.8, handle_llnub=True)
                s.snapshot(f"act_{label}_hover")
                xdo(DISPLAY, "mouseup", "1")
                s.drain(10.0, handle_llnub=True)
            elif kind == "cmd":
                s.cmd_key(arg)
                s.drain(8.0, handle_llnub=True)
            shot = s.snapshot(f"act_{label}_after")
            new_evs = s.events[ev_before:]
            verdict, faults = classify_events(new_evs)
            results.append({
                "category": "Menu Action",
                "target": label,
                "verdict": verdict,
                "new_events": new_evs,
                "faults": faults,
                "screenshot": shot,
            })
            print(f"[ACTION {label:<24s}] verdict={verdict} faults={len(faults)} shot={shot}")
            for f in faults:
                print(f"    -> {f['type_hex']} t={f['t']}s {f.get('msg', f.get('decoded_044d', ''))}")
        finally:
            s.close()
    return results


def run_app_launches() -> list:
    # Copland HD is ALREADY selected on desktop boot, so step 0 is Cmd+O directly!
    apps = [
        ("GXSlidemaster", "Mac OS 8 Applications/GXSlidemaster", [None, "mac os 8", "gx"]),
        ("SoundsAndMonitors", "Mac OS Folder/Control Panels/Sounds & Monitors", [None, "mac os f", "control p", "sounds"]),
        ("StartupOpenTptATBC", "Mac OS 8 Applications/StartupOpenTptATBC", [None, "mac os 8", "sta"]),
        ("Chooser", "Mac OS Folder/Apple Menu Items/Chooser", [None, "mac os f", "apple m", "cho"]),
        ("AppleTalk_Setup", "Mac OS Folder/Apple Menu Items/AppleTalk Setup", [None, "mac os f", "apple m", "app"]),
        ("PDDMaker_GX", "Desktop/PDDMaker GX", ["pdd"]),
    ]
    results = []
    for name, path_desc, steps in apps:
        s = LiveSession(f"app_{name}")
        try:
            assert s.start_and_boot_desktop(40.0), f"Desktop boot failed for {name}"
            ev_before = len(s.events)
            for idx, kw in enumerate(steps):
                if kw is not None:
                    s.press_keys(kw)
                    s.drain(1.0, handle_llnub=True)
                s.cmd_key("o")
                wait_t = 14.0 if idx == len(steps) - 1 else 4.0
                s.drain(wait_t, handle_llnub=True)
                if idx == len(steps) - 2:
                    s.snapshot(f"app_{name}_folder")
            shot = s.snapshot(f"app_{name}_launched")
            new_evs = s.events[ev_before:]
            verdict, faults = classify_events(new_evs)
            if (name == "SoundsAndMonitors" and verdict == "SURVIVED"
                    and (not shot or min(colour_strip_levels(OUT_DIR / shot)) < 10)):
                verdict = "PANEL_NOT_OPENED"  # no crash, but the panel's colour strip is not on screen
            results.append({
                "category": "Native Application Launch",
                "target": name,
                "hfs_path": path_desc,
                "verdict": verdict,
                "new_events": new_evs,
                "faults": faults,
                "screenshot": shot,
            })
            print(f"[APP {name:<20s}] verdict={verdict} faults={len(faults)} shot={shot}")
            for f in faults:
                print(f"    -> {f['type_hex']} t={f['t']}s {f.get('msg', f.get('decoded_044d', ''))}")
        finally:
            s.close()
    return results


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=["menubar", "apps", "all"], default="all")
    args = ap.parse_args()

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    report_path = OUT_DIR / f"b2s_gui_audit_{args.mode}.json"
    data = {}
    if args.mode in ("menubar", "all"):
        data["menubar"] = run_menubar_sweep()
    if args.mode in ("apps", "all"):
        data["apps"] = run_app_launches()
    report_path.write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(f"\n[SAVED] {report_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
