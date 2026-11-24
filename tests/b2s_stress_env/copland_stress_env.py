#!/usr/bin/env python3
"""
copland_stress_env.py — Clean, Separated Beta B2-S Stress Test Environment for Copland D11E4.

Provides fully isolated per-run workspaces (dedicated scratch disk copy, isolated NVRAM/PRAM,
per-run Unix serial socket, dedicated Xvfb display :45, structured LLNub telemetry, framebuffer
Sad-Mac/freeze detection, and executable pass/fail assertions) without touching Beta B2 FINAL
or legacy harness fixtures.
"""
from __future__ import annotations

import hashlib
import json
import os
import select
import shutil
import socket
import struct
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
WORKSPACE_ROOT = REPO_ROOT.parent

# Reuse pure protocol & display helpers without sharing mutable fixture directories
sys.path.insert(0, str(WORKSPACE_ROOT / "artifacts/copland_emu/a2_harness"))
from copland_a2_harness import (  # noqa: E402
    P2_FORTH_LINES,
    ensure_xvfb,
    llnub_frame,
    parse_llnub_frames,
    save_frame_png,
    xdo,
)
sys.path.insert(0, str(WORKSPACE_ROOT / "artifacts/copland_emu/a4_stress"))
from run_a4_side_by_side_stress import decode_044d_exception  # noqa: E402


DEFAULT_ENV_ROOT = WORKSPACE_ROOT / "artifacts/copland_emu/b2s_stress_env"
DEFAULT_GOLDEN_IMG = DEFAULT_ENV_ROOT / "golden/copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img"
DEFAULT_OFPT_SCRIPT = WORKSPACE_ROOT / "artifacts/copland_emu/a2_harness/ofpt/ofpt_4177.txt"
DEFAULT_DINGUS_BIN = WORKSPACE_ROOT / "artifacts/copland_emu/dingusppc/build/bin/dingusppc"
DEFAULT_ROM_PATH = (
    WORKSPACE_ROOT
    / "user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM"
)


def ram_mb_to_bank_args(ram_mb: int) -> list[str]:
    """Map requested total RAM (MB) to valid pm7500 Hammerhead DIMM bank CLI arguments."""
    mapping = {
        16: ["--rambank1_size", "16"],
        32: ["--rambank1_size", "32"],
        64: ["--rambank1_size", "64"],
        128: ["--rambank1_size", "128"],
        256: ["--rambank1_size", "128", "--rambank2_size", "128"],
    }
    if ram_mb not in mapping:
        raise ValueError(f"Unsupported ram_mb={ram_mb}; supported values: {sorted(mapping)}")
    return mapping[ram_mb]


def decode_0451_message(pay: bytes) -> str:
    """Extract human-readable PrintfMsg / DebugAssert text from an LLNub 0x0451 packet."""
    if len(pay) >= 28:
        plen = pay[26]
        if 1 <= plen <= len(pay) - 27:
            txt = pay[27 : 27 + plen].decode("latin1", errors="replace").strip()
            if txt:
                return txt
    raw = pay[6:].decode("latin1", errors="replace")
    cleaned = "".join(ch if 32 <= ord(ch) <= 126 else " " for ch in raw)
    return " ".join(cleaned.split())


def analyze_framebuffer(png_path: Path) -> dict[str, Any]:
    """Classify a captured Copland framebuffer PNG for pre-LLNub halts (Sad Picasso Mac,
    black screen, missing Platinum menu bar) and compute a deterministic frame hash for
    freeze detection.
    """
    from PIL import Image

    im = Image.open(png_path).convert("RGB")
    w, h = im.size
    frame_sha16 = hashlib.sha256(im.tobytes()).hexdigest()[:16]

    top_strip = [im.getpixel((x, y)) for y in range(2, min(16, h), 2) for x in range(10, max(11, w - 10), 8)]
    bright_top = sum(1 for r, g, b in top_strip if r > 200 and g > 200 and b > 200) / max(1, len(top_strip))
    midgray_top = sum(
        1 for r, g, b in top_strip if 125 <= r <= 170 and abs(r - g) < 8 and abs(g - b) < 8
    ) / max(1, len(top_strip))

    cx0, cx1 = int(w * 0.367), int(w * 0.633)
    cy0, cy1 = int(h * 0.354), int(h * 0.646)
    center = [im.getpixel((x, y)) for y in range(cy0, cy1, 4) for x in range(cx0, cx1, 4)]
    picasso_blue = sum(1 for r, g, b in center if b > 180 and (b - r) > 40) / max(1, len(center))

    border = [im.getpixel((x, y)) for y in range(50, max(51, h - 50), 8) for x in range(4, min(30, w), 6)]
    midgray_border = sum(
        1 for r, g, b in border if 125 <= r <= 170 and abs(r - g) < 8 and abs(g - b) < 8
    ) / max(1, len(border))

    all_px = [im.getpixel((x, y)) for y in range(0, h, 16) for x in range(0, w, 16)]
    black_ratio = sum(1 for r, g, b in all_px if r < 15 and g < 15 and b < 15) / max(1, len(all_px))

    if midgray_top >= 0.85 and midgray_border >= 0.85 and picasso_blue >= 0.35 and bright_top <= 0.05:
        status = "SAD_MAC_HALT"
    elif black_ratio >= 0.95:
        status = "BLACK_SCREEN_HALT"
    elif bright_top < 0.50:
        status = "NO_MENU_BAR_STALL"
    else:
        status = "DESKTOP_OK"

    return {
        "path": str(png_path),
        "status": status,
        "frame_sha16": frame_sha16,
        "metrics": {
            "top_bright": round(bright_top, 3),
            "top_midgray": round(midgray_top, 3),
            "border_midgray": round(midgray_border, 3),
            "picasso_blue": round(picasso_blue, 3),
            "black_ratio": round(black_ratio, 3),
        },
    }


def detect_framebuffer_freeze(prev_fb: dict[str, Any], cur_fb: dict[str, Any]) -> bool:
    """Return True if two consecutive post-action framebuffers are byte-for-byte identical."""
    return bool(prev_fb.get("frame_sha16")) and prev_fb.get("frame_sha16") == cur_fb.get("frame_sha16")


def classify_llnub_events(
    events: list[dict[str, Any]],
    fb_faults: list[dict[str, Any]] | None = None,
) -> tuple[str, list[dict[str, Any]]]:
    """Separate fatal hardware exceptions (0x044d/0x044c), DebugAssert halts (0x0451),
    and pre-LLNub framebuffer halts (SAD_MAC_HALT / BLACK_SCREEN_HALT / NO_MENU_BAR_STALL).
    """
    fatal = [e for e in events if e["type_hex"] in ("0x044d", "0x044c")]
    asserts = [e for e in events if e["type_hex"] == "0x0451"]
    fb_list = list(fb_faults or [])
    if fatal:
        return "FATAL_EXCEPTION", fatal + asserts + fb_list
    if asserts:
        return "DEBUG_ASSERT_HALT", asserts + fb_list
    if fb_list:
        statuses = {f.get("status") for f in fb_list}
        if "SAD_MAC_HALT" in statuses:
            return "SAD_MAC_HALT", fb_list
        if "BLACK_SCREEN_HALT" in statuses:
            return "BLACK_SCREEN_HALT", fb_list
        if "FRAMEBUFFER_FREEZE" in statuses:
            return "FRAMEBUFFER_FREEZE", fb_list
        return "NO_MENU_BAR_STALL", fb_list
    return "SURVIVED", []


@dataclass
class StressEnvConfig:
    run_name: str
    ram_mb: int = 128
    cpu: str = "601"
    display: str = ":45"
    desktop_wait_sec: float = 45.0
    env_root: Path = field(default_factory=lambda: DEFAULT_ENV_ROOT)
    golden_img: Path = field(default_factory=lambda: DEFAULT_GOLDEN_IMG)
    ofpt_script: Path = field(default_factory=lambda: DEFAULT_OFPT_SCRIPT)
    dingus_bin: Path = field(default_factory=lambda: DEFAULT_DINGUS_BIN)
    rom_path: Path = field(default_factory=lambda: DEFAULT_ROM_PATH)
    keep_scratch: bool = False
    wipe_nvram: bool = False


class CoplandStressSession:
    """Isolated single-boot DingusPPC pm7500 session for standardized stress testing."""

    def __init__(self, cfg: StressEnvConfig):
        self.cfg = cfg
        ts = time.strftime("%Y%m%d_%H%M%S")
        self.run_dir = cfg.env_root / "runs" / f"{ts}_{cfg.run_name}"
        self.shots_dir = self.run_dir / "screenshots"
        self.scratch_img = self.run_dir / "scratch.img"
        self.sock_path = self.run_dir / "dingussocket"
        self.bmp_path = Path("/tmp/frame.bmp")

        self.proc: subprocess.Popen | None = None
        self.sock: socket.socket | None = None
        self.wid: str = ""
        self.cur_x: int = 15
        self.cur_y: int = 15
        self.llnub_buf = bytearray()
        self.events: list[dict[str, Any]] = []
        self.snapshots: list[dict[str, Any]] = []
        self.fb_faults: list[dict[str, Any]] = []
        self.boot_t0: float = 0.0

    def _find_dingus_wid(self) -> str:
        env = os.environ.copy()
        env["DISPLAY"] = self.cfg.display
        r = subprocess.run(
            ["xdotool", "search", "--name", "DingusPPC"],
            env=env,
            capture_output=True,
            text=True,
        )
        wids = [w.strip() for w in r.stdout.splitlines() if w.strip()]
        return wids[-1] if wids else ""

    def _seed_nvram_files(self) -> None:
        if self.cfg.wipe_nvram:
            return
        golden_dir = self.cfg.env_root / "golden"
        for base in ("nvram", "pram"):
            ram_specific = golden_dir / f"{base}_{self.cfg.ram_mb}mb.bin"
            default_seed = golden_dir / f"{base}.bin"
            src = ram_specific if ram_specific.exists() else default_seed
            if src.exists():
                shutil.copyfile(src, self.run_dir / f"{base}.bin")

    def start_and_boot_desktop(self) -> bool:
        self.shots_dir.mkdir(parents=True, exist_ok=True)
        if not self.cfg.golden_img.exists():
            raise FileNotFoundError(f"Golden image missing: {self.cfg.golden_img}")
        shutil.copyfile(self.cfg.golden_img, self.scratch_img)
        self._seed_nvram_files()
        if self.sock_path.exists():
            self.sock_path.unlink()
        if self.bmp_path.exists():
            self.bmp_path.unlink()

        ensure_xvfb(self.cfg.display)
        env = os.environ.copy()
        env["DISPLAY"] = self.cfg.display

        cmd = [
            str(self.cfg.dingus_bin),
            "-m", "pm7500",
            "--cpu", self.cfg.cpu,
            "-b", str(self.cfg.rom_path),
            "-w", ".",
            "--hdd_img", str(self.scratch_img),
            "--serial_backend", "socket",
            *ram_mb_to_bank_args(self.cfg.ram_mb),
            "--mon_id", "HiRes12-14in",
            "--swap-command-option",
            "--setenv", "auto-boot?=false",
            "--setenv", "input-device=ttya",
            "--setenv", "output-device=ttya",
            "-r",
        ]
        self.proc = subprocess.Popen(
            cmd,
            cwd=str(self.run_dir),
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )

        for _ in range(120):
            if self.sock_path.exists():
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    link = Path(f"/tmp/b2s_sock_{os.getpid()}.sock")
                    if link.exists() or link.is_symlink():
                        link.unlink()
                    link.symlink_to(self.sock_path)
                    try:
                        s.connect(str(link))
                    finally:
                        if link.is_symlink():
                            link.unlink()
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

        ofpt_lines = (
            self.cfg.ofpt_script.read_text(encoding="latin1")
            .replace("\r\n", "\n")
            .replace("\r", "\n")
            .splitlines()
        )
        for ln in ofpt_lines:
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
        self.drain(self.cfg.desktop_wait_sec, handle_llnub=True)
        self.wid = self._find_dingus_wid()
        if self.wid:
            xdo(self.cfg.display, "windowactivate", "--sync", self.wid)
            xdo(self.cfg.display, "mousemove", "--window", self.wid, "15", "15")
            self.cur_x, self.cur_y = 15, 15
            self.drain(0.4, handle_llnub=True)
        return True

    def send_bytes(self, data: bytes, delay: float = 0.003) -> None:
        assert self.sock is not None
        self.sock.setblocking(True)
        self.sock.settimeout(5.0)
        for i in range(0, len(data), 8):
            self.sock.sendall(data[i : i + 8])
            if delay:
                time.sleep(delay)
        self.sock.setblocking(False)

    def drain(self, sec: float = 0.5, stop_pat: bytes | None = None, handle_llnub: bool = True) -> bytes:
        assert self.sock is not None
        buf = bytearray()
        t0 = time.time()
        while time.time() - t0 < sec:
            r, _, _ = select.select([self.sock], [], [], 0.05)
            if r:
                try:
                    c = self.sock.recv(4096)
                except BlockingIOError:
                    continue
                if not c:
                    break
                buf.extend(c)
                if handle_llnub:
                    self.llnub_buf.extend(c)
                    for _hck, _dck, dlen, pay in parse_llnub_frames(self.llnub_buf):
                        seq, ptype = struct.unpack(">HH", pay[:4])
                        t_rel = round(time.time() - self.boot_t0, 2)
                        ev: dict[str, Any] = {
                            "t": t_rel,
                            "seq": seq,
                            "type_hex": f"0x{ptype:04x}",
                            "len": dlen,
                        }
                        if ptype == 0x0451:
                            ev["msg"] = decode_0451_message(pay)
                        elif ptype == 0x044d:
                            ev["decoded_044d"] = decode_044d_exception(pay)
                        self.events.append(ev)
                        self.send_bytes(llnub_frame(seq, 0x0002), 0.0)
                if stop_pat and stop_pat in buf:
                    break
        return bytes(buf)

    def move_to(self, tx: int, ty: int, step: int = 4) -> None:
        if not self.wid:
            return
        cx, cy = self.cur_x, self.cur_y
        while cx != tx or cy != ty:
            dx = tx - cx
            dy = ty - cy
            cx += max(-step, min(step, dx))
            cy += max(-step, min(step, dy))
            xdo(self.cfg.display, "mousemove", "--window", self.wid, str(cx), str(cy))
            time.sleep(0.015)
        self.cur_x, self.cur_y = tx, ty
        self.drain(0.15, handle_llnub=True)

    def drag_menu(self, x1: int, y1: int, x2: int, y2: int, hold_sec: float = 0.8) -> None:
        self.move_to(x1, y1)
        xdo(self.cfg.display, "mousedown", "1")
        self.drain(0.8, handle_llnub=True)
        self.move_to(x2, y2, step=3)
        self.drain(hold_sec, handle_llnub=True)
        xdo(self.cfg.display, "mouseup", "1")

    def press_keys(self, text: str) -> None:
        for ch in text:
            ks = "space" if ch == " " else ch
            xdo(self.cfg.display, "key", ks)
            time.sleep(0.14)

    def cmd_key(self, ch: str) -> None:
        xdo(self.cfg.display, "keydown", "Alt_L")
        time.sleep(0.08)
        xdo(self.cfg.display, "key", ch)
        time.sleep(0.08)
        xdo(self.cfg.display, "keyup", "Alt_L")

    def snapshot(self, name: str, expect_change: bool = False) -> Path:
        if self.bmp_path.exists():
            self.bmp_path.unlink()
        xdo(self.cfg.display, "key", "F12")
        prev_sz = -1
        for _ in range(60):
            if self.bmp_path.exists():
                sz = self.bmp_path.stat().st_size
                if sz >= 921600 and sz == prev_sz:
                    break
                prev_sz = sz
            time.sleep(0.05)
        stem = name[:-4] if name.endswith(".png") else name
        out_png = self.shots_dir / f"{stem}.png"
        if not self.bmp_path.exists():
            raise RuntimeError(f"DingusPPC did not write {self.bmp_path} for snapshot {name}")
        from PIL import Image

        Image.open(self.bmp_path).convert("RGB").save(out_png)
        fb = analyze_framebuffer(out_png)
        fb["t"] = round(time.time() - self.boot_t0, 2) if self.boot_t0 else 0.0
        fb["name"] = stem
        if expect_change and self.snapshots and detect_framebuffer_freeze(self.snapshots[-1], fb):
            fb["freeze_detected"] = True
            self.fb_faults.append(
                {
                    "t": fb["t"],
                    "type_hex": "0xFB02",
                    "status": "FRAMEBUFFER_FREEZE",
                    "snapshot": stem,
                    "frame_sha16": fb["frame_sha16"],
                }
            )
        self.snapshots.append(fb)
        if fb["status"] != "DESKTOP_OK":
            self.fb_faults.append(
                {
                    "t": fb["t"],
                    "type_hex": "0xFB01",
                    "status": fb["status"],
                    "snapshot": stem,
                    "metrics": fb["metrics"],
                }
            )
        return out_png

    def verdict(self, since_idx: int = 0, fb_since_idx: int = 0) -> tuple[str, list[dict[str, Any]]]:
        return classify_llnub_events(self.events[since_idx:], self.fb_faults[fb_since_idx:])

    def save_report(self, extra: dict[str, Any] | None = None) -> Path:
        verdict, faults = self.verdict()
        payload = {
            "run_name": self.cfg.run_name,
            "ram_mb": self.cfg.ram_mb,
            "cpu": self.cfg.cpu,
            "golden_img": str(self.cfg.golden_img),
            "verdict": verdict,
            "fault_count": len(faults),
            "faults": faults,
            "events": self.events,
            "snapshots": self.snapshots,
            "fb_faults": self.fb_faults,
        }
        if extra:
            payload.update(extra)
        out = self.run_dir / "result.json"
        out.write_text(json.dumps(payload, indent=2), encoding="utf-8")
        return out

    def close(self) -> None:
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None
        if self.proc is not None:
            try:
                self.proc.terminate()
                self.proc.wait(timeout=3)
            except Exception:
                try:
                    self.proc.kill()
                except Exception:
                    pass
            self.proc = None
        if not self.cfg.keep_scratch and self.scratch_img.exists():
            self.scratch_img.unlink()
