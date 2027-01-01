#!/usr/bin/env python3
"""
copland_stress_env.py — Clean, Separated Beta B2-S Stress Test Environment for Copland D11E4.

Provides fully isolated per-run workspaces (dedicated scratch disk copy, isolated NVRAM/PRAM,
per-run Unix serial socket, dedicated Xvfb display :45, structured LLNub telemetry, framebuffer
Sad-Mac/freeze detection, and executable pass/fail assertions) without touching Beta B2 FINAL
or legacy harness fixtures.
"""
from __future__ import annotations

import fcntl
import hashlib
import json
import os
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import time
from collections import deque
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

# Owner directive 2026-11-30: every screenshot is copied to the central screenshots/ repository.
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "screenshots"))
try:
    from screenshot_archive import archive_screenshot  # noqa: E402
except ImportError:  # relocated copy of this harness: archiving unavailable, never fatal
    def archive_screenshot(*_a, **_k):
        return None

REPO_ROOT = Path(__file__).resolve().parents[2]
WORKSPACE_ROOT = REPO_ROOT.parent

# Reuse pure protocol & display helpers when legacy artifacts/ tree is present;
# otherwise use self-contained local equivalents so clean checkouts work standalone.
_A2_HARNESS_DIR = WORKSPACE_ROOT / "artifacts/copland_emu/a2_harness"
_A4_STRESS_DIR = WORKSPACE_ROOT / "artifacts/copland_emu/a4_stress"

P2_FORTH_LINES = [
    "dev /chaos/control",
    "hex",
    "82015818 encode-int 0 encode-int encode+",
    "90000000 encode-int encode+ 0 encode-int encode+",
    "04000000 encode-int encode+ 82015814 encode-int encode+",
    "0 encode-int encode+ 94000000 encode-int encode+",
    "0 encode-int encode+ 00001000 encode-int encode+",
    '" assigned-addresses" property',
    "device-end",
]


def _llnub_cksum(data: bytes) -> int:
    if len(data) % 2:
        data += b"\x00"
    s = 0
    for i in range(0, len(data), 2):
        s = (s + struct.unpack(">H", data[i : i + 2])[0]) & 0xFFFF
    return s


# Seq-matched reply type that is neither ACK (2) nor NAK (1): TNubPacket::DoNubTransaction returns
# -27139 for it, which TLLNub reports to the kernel as "debugger declined" (see decline_task_exceptions).
LLNUB_REPLY_DECLINE = 0x0000

# op 105 Continue body, host format L{LLD}W (22 B): task, {process ids}, final W = propagate flag.
# W=0 = "Run" (resume at the halted PC), W=1 = "Propagate Exception" to the task's handler.
LLNUB_CONTINUE_RUN = struct.pack(">IIIQH", 0, 0, 0, 0, 0)
LLNUB_CONTINUE_PROPAGATE = struct.pack(">IIIQH", 0, 0, 0, 0, 1)

# Guest->host notification types, from the host side: Power Mac Debugger 2.1d13 (D11E4 CD,
# data-fork SHA-256 dbab4037c6dd) TNub::HandleNubPacket dispatch. VERIFIED 2026-11-30.
LLNUB_NOTIFICATION_NAMES = {
    0x03E8: "ConnectToHost", 0x044C: "TaskCreated", 0x044D: "TaskHalted",
    0x044E: "TaskTerminated", 0x044F: "ProcessDied", 0x0450: "LoaderEvent",
    0x0451: "PrintfMsg", 0x0456: "NubReturned", 0x0458: "GenericNubAlert",
    0x0459: "ProcessCreated", 0x045A: "LanguageException",
}


# PrintfMsg (0x0451) texts triaged as benign debug-build output (F-23 follow-up, 2026-11-30): each
# trigger was captured live with --capture-assert-context and the code path read in the binary;
# all three report and then carry on correctly. They are still recorded (event "known_benign") and
# always continued, but do not count as faults unless count_known_benign_asserts is set. Matching
# is by message text only: a new caller of the same assert would also match, so re-capture after
# changes in the libraries named here. Evidence: documentation/
# failures/F-23_windownudging-assert-cascade.md section 2.6.
KNOWN_BENIGN_PRINTF: tuple[tuple[str, str], ...] = (
    # Displays DM_RedrawAll (code+0x1314): unconditional DebugStr before AdjustToNewDeviceLayout on
    # every display reconfiguration (caller: Monitors CP .ChangeColorBW -> SetDepth -> DMSetDisplayMode).
    ("DM_RedrawAll-about-to-adjust", r"^about to adjust$"),
    # Windows PostUpdateEvent (code+0x8e8c) ignores an empty update region after reporting it.
    # Caller: DesktopAnimation deskAnimUpdatedProperty+0x270 -> InvalWindowRgn(desk, fDesktopRgn).
    ("WindowEvents.c-976-empty-update-rgn",
     r'"!EmptyRgn\(rgnToUpdate\)".*exception_PostUpdateEvent_rgnToUpdate.*:Source:WindowEvents\.c"; Line 976 '),
    # CoreClassicButtons PushButtonGetIndicatorType (code+0x734): hilite not 0/10/255 -> drawn
    # normal. Caller: Monitors CP .FlashControl -> HiliteControl(ctl, 1) (classic part-code flash).
    ("CoreClassicButtons.c-590-hilite-1", r'Assert\s+"false".*:CoreClassicButtons\.c"; Line 590 '),
)


def known_benign_id(msg: str | None) -> str | None:
    """Return the KNOWN_BENIGN_PRINTF id whose pattern matches a 0x0451 message, else None."""
    for bid, pat in KNOWN_BENIGN_PRINTF:
        if msg and re.search(pat, msg, re.S):
            return bid
    return None


def llnub_frame(seq: int, ptype: int, body: bytes = b"") -> bytes:
    payload = struct.pack(">HH", seq & 0xFFFF, ptype) + body  # 16 bits: the nub wraps after 65535 frames
    dck = _llnub_cksum(payload)
    hck = (dck + len(payload)) & 0xFFFF
    inner = struct.pack(">HHH", hck, dck, len(payload)) + payload
    return b"\xbd\xbd" + inner.replace(b"\xbd", b"\xbd\x9d")


def parse_llnub_frames(buf: bytearray) -> list[tuple[int, int, int, bytes]]:
    frames: list[tuple[int, int, int, bytes]] = []
    while True:
        idx = buf.find(b"\xbd\xbd")
        if idx < 0:
            break
        if idx > 0:
            del buf[:idx]
        pos = 2
        unesc: bytearray | None = bytearray()
        need_more = False
        while pos < len(buf) and unesc is not None:
            b = buf[pos]
            if b == 0xBD:
                if pos + 1 >= len(buf):
                    need_more = True
                    break
                if buf[pos + 1] == 0x9D:
                    unesc.append(0xBD)
                    pos += 2
                elif buf[pos + 1] == 0xBD:
                    del buf[:pos]
                    unesc = None
                    break
                else:
                    unesc.append(b)
                    pos += 1
            else:
                unesc.append(b)
                pos += 1
            if unesc is not None and len(unesc) >= 6:
                hck, dck, dlen = struct.unpack(">HHH", unesc[:6])
                if len(unesc) == 6 + dlen:
                    frames.append((hck, dck, dlen, bytes(unesc[6:])))
                    del buf[:pos]
                    unesc = None
                    break
        if need_more or (unesc is not None):
            break
    return frames


def decode_044d_exception(pay: bytes) -> dict[str, Any]:
    """Decode Copland NuKernel TLLNub 0x044d (1101) exception report frame."""
    info: dict[str, Any] = {"raw_len": len(pay), "raw_hex": pay.hex()}
    if len(pay) >= 12:
        info["seq"] = struct.unpack(">H", pay[0:2])[0]
        info["ptype"] = f"0x{struct.unpack('>H', pay[2:4])[0]:04x}"
        info["hdr_word0"] = f"0x{struct.unpack('>I', pay[4:8])[0]:08x}"
        info["exc_vector"] = f"0x{struct.unpack('>H', pay[8:10])[0]:04x}"
        info["sub_code"] = f"0x{struct.unpack('>I', pay[10:14])[0]:08x}"
    words_p2 = []
    for off in range(6, len(pay) - 3, 4):
        w = struct.unpack(">I", pay[off : off + 4])[0]
        words_p2.append({"off": f"+0x{off:02x}", "val": f"0x{w:08x}"})
    info["words_off6"] = words_p2
    return info


# Memory bound for the event list (2026-12-31). A decoded 0x044d is about 19 KB of Python objects, and one
# isolation run causes about 112,500 recovered faults: with full detail for each the harness passed its 3 GB cap
# and died before it wrote the report. A 0x044d that was passed to the task's own handler keeps the decoded
# form only for the first EVENT_044D_DETAIL; later ones are stored compactly, with the whole frame in raw_hex,
# so decode_044d_exception can rebuild them. No event is dropped or moved.
EVENT_044D_DETAIL = 500
EVENT_044D_CONTEXT = 16      # compact events decoded again when the guest reports an unhandled exception
EVENT_044D_CONTEXT_MAX = 2000   # most events decoded again in one session (about 40 MB)


def default_display() -> str:
    """X display for new sessions: $COPLAND_EMU_DISPLAY (set per slot by tools/scripts/emu_slot.sh) or ":45"."""
    return os.environ.get("COPLAND_EMU_DISPLAY", "").strip() or ":45"


def _xvfb_pids(display: str) -> list[int]:
    """PIDs of Xvfb processes whose first argument is exactly `display` (":5" never matches ":50")."""
    pids = []
    for entry in Path("/proc").iterdir():
        if not entry.name.isdigit():
            continue
        try:
            argv = (entry / "cmdline").read_bytes().split(b"\0")
        except OSError:
            continue
        if len(argv) >= 2 and os.path.basename(argv[0].decode("latin1")) == "Xvfb" and argv[1].decode("latin1") == display:
            pids.append(int(entry.name))
    return pids


def _x_lock_is_live(lock_file: Path) -> bool:
    """True when the X lock file names a live X server process (so the lock is not stale)."""
    try:
        pid = int(lock_file.read_text().strip())
        comm = Path(f"/proc/{pid}/comm").read_text().strip()
    except (OSError, ValueError):
        return False
    return comm.startswith("X")   # Xvfb, Xorg, Xwayland, Xvnc


def ensure_xvfb(display: str | None = None) -> subprocess.Popen | None:
    """Ensure Xvfb is listening on display (default: default_display()); clean stale lock files if not running.

    The display is matched exactly. Only this display's own lock and socket are ever removed, and only when
    no X server is alive for it. A per-display guard file serializes harnesses that start the same display at
    the same moment; harnesses starting different displays use different guards and never wait on each other."""
    display = display or default_display()
    disp_num = display.lstrip(":")
    if not disp_num.isdigit():
        raise ValueError(f"bad X display {display!r}")
    sock_file = Path(f"/tmp/.X11-unix/X{disp_num}")
    lock_file = Path(f"/tmp/.X{disp_num}-lock")
    guard = Path(f"/tmp/.copland-xvfb-{disp_num}.guard")
    with open(guard, "a+") as g:
        fcntl.flock(g, fcntl.LOCK_EX)
        if _xvfb_pids(display):
            for _ in range(30):     # another harness may have just started it: wait for its socket
                if sock_file.exists():
                    break
                time.sleep(0.1)
            return None
        if _x_lock_is_live(lock_file):
            return None             # some other live X server owns this display: leave its files alone
        if lock_file.exists():
            lock_file.unlink()
        if sock_file.exists():
            sock_file.unlink()
        xproc = subprocess.Popen(
            ["Xvfb", display, "-screen", "0", "1024x768x24", "-s", "0"],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        for _ in range(30):
            if sock_file.exists():
                break
            time.sleep(0.1)
        return xproc


def xdo(display: str, *args: str) -> subprocess.CompletedProcess:
    env = os.environ.copy()
    env["DISPLAY"] = display
    return subprocess.run(["xdotool", *args], env=env, capture_output=True, text=True)


if (_A2_HARNESS_DIR / "copland_a2_harness.py").exists():
    sys.path.insert(0, str(_A2_HARNESS_DIR))
    from copland_a2_harness import P2_FORTH_LINES, llnub_frame, parse_llnub_frames  # type: ignore # noqa: E402,F811
if (_A4_STRESS_DIR / "run_a4_side_by_side_stress.py").exists():
    sys.path.insert(0, str(_A4_STRESS_DIR))
    from run_a4_side_by_side_stress import decode_044d_exception  # type: ignore # noqa: E402,F811


def _first_existing(candidates: list[Path]) -> Path:
    for p in candidates:
        if p.exists():
            return p
    return candidates[0]


DEFAULT_ENV_ROOT = (
    WORKSPACE_ROOT / "artifacts/copland_emu/b2s_stress_env"
    if (WORKSPACE_ROOT / "artifacts/copland_emu/b2s_stress_env").exists()
    else REPO_ROOT / "build/b2s_stress_env"
)
DEFAULT_GOLDEN_IMG = _first_existing([
    WORKSPACE_ROOT / "artifacts/copland_emu/b2s_stress_env/golden/copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img",
    REPO_ROOT / "assets/disk-images/copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img",
    REPO_ROOT / "Copland_Master_Archive_Alpha_v3.0_to_Beta_v2.1_Complete/builds/disk_images/copland_b2_outer_banks.img",
])
# pmg3dt (Beige G3) needs the Gossamer-patched image; booting the pm7500 image on pmg3dt ends in
# "IO System startup failure" (run 20261130_173559). Used when --machine pmg3dt and no
# --golden-img override is given.
DEFAULT_GOSSAMER_GOLDEN_IMG = REPO_ROOT / "assets/disk-images/copland_b2s_256mb_gossamer.img"
DEFAULT_OFPT_SCRIPT = _first_existing([
    REPO_ROOT / "tests/fixtures/ofpt/ofpt_4177.txt",
    WORKSPACE_ROOT / "artifacts/copland_emu/a2_harness/ofpt/ofpt_4177.txt",
])
DEFAULT_GOSSAMER_SHIM = REPO_ROOT / "tools/boot/gossamer_of20f1_powersurge_shim.fs"
DEFAULT_DINGUS_BIN = _first_existing([
    REPO_ROOT / "third_party/dingusppc/build/bin/dingusppc",
    WORKSPACE_ROOT / "artifacts/copland_emu/dingusppc/build/bin/dingusppc",
])
DEFAULT_ROM_PATH = _first_existing([
    REPO_ROOT / "assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM",
    WORKSPACE_ROOT / "user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM",
])
DEFAULT_G3_ROM_PATH = _first_existing([
    REPO_ROOT / "assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM",
    WORKSPACE_ROOT / "artifacts/copland_emu/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM",
])

# Power Mac 7100/80 (pm7100, PDM board, added 2026-12-07). It boots a 7100 variant of the B3
# pm7500 golden, made by the 7100 image builder (tools/scripts/build_pm7100.sh; its Apple inputs and
# the images are never committed); see documentation/testing/CST_Suite_Specification.md §3.1
# ("all current builds").
DEFAULT_PM7100_GOLDEN_IMG = REPO_ROOT / "assets/disk-images/copland_b3_piedmont_256mb_pm7100.img"
DEFAULT_PM7100_ROM_PATH = _first_existing([
    REPO_ROOT / "assets/rom/1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM",
    WORKSPACE_ROOT / "Old_World_Mac_Roms/4MB ROMs/1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM",
])
# Machines without Open Firmware in ROM: no "0 >" prompt, the image boots unattended (the 7100
# image's Mac OS Loader carries its own boot settings), and the CST firmware layer does not apply.
# Beta B3 machine-model work (owner, 2026-12-07): the 6100 and 8100 are the same PDM board family
# and boot the same PDM image; the 7200 (Catalyst), 8500 and 9500 (TNT) boot the pm7500 image and
# take the same Open Firmware 1.0.5 boot words.
PDM_MACHINES = {"pm6100", "pm7100", "pm8100"}
OF105_MACHINES = {"pm7500", "pm7200", "pm8500", "pm9500"}
NO_OPEN_FIRMWARE_MACHINES = set(PDM_MACHINES)
ALL_MACHINES = sorted(PDM_MACHINES | OF105_MACHINES | {"pmg3dt"})
DEFAULT_PDM_ROM_PATH = _first_existing([
    REPO_ROOT / "assets/rom/1994-03 - 9FEB69B3 - Power Mac 6100 & 7100 & 8100.ROM",
    WORKSPACE_ROOT / "Old_World_Mac_Roms/4MB ROMs/1994-03 - 9FEB69B3 - Power Mac 6100 & 7100 & 8100.ROM",
])
# Power Mac 9500: no built-in video; it shipped with a PCI display card. DingusPPC's ATI Mach64 GX goes in
# slot A1 and loads its expansion ROM from the run directory under the fixed name below. The harness always
# uses the project's stand-in FCode ROM (owner-approved 2026-12-07; no Apple code), generated by the C99 tool
# tools/pci-display/mach64_fcode_rom.c, which installs an OF 1.0.5 fb8 display node "ATY,mach64" that the
# Copland Tertiary Loader and D11E4's own FBufATIPlugin both accept.
PCI_DISPLAY_CARD = {"pm9500": ("--pci_A1", "AtiMach64Gx")}
MACH64_ROM_NAME = "113-32900-004_Apple_MACH64.bin"
MACH64_ROM_TOOL = REPO_ROOT / "tools/pci-display/mach64_fcode_rom.c"
MACH64_ROM_OUT = REPO_ROOT / "build/pci_display" / MACH64_ROM_NAME


def ensure_mach64_standin_rom() -> Path:
    """Build the stand-in Mach64 card ROM (C99 tool) into build/pci_display/ and return its path."""
    MACH64_ROM_OUT.parent.mkdir(parents=True, exist_ok=True)
    exe = MACH64_ROM_OUT.parent / "mach64_fcode_rom"
    if not exe.exists() or exe.stat().st_mtime < MACH64_ROM_TOOL.stat().st_mtime:
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-O2", "-o", str(exe), str(MACH64_ROM_TOOL)],
                       check=True)
    subprocess.run([str(exe), str(MACH64_ROM_OUT)], check=True, capture_output=True)
    return MACH64_ROM_OUT


# Per-model profiles for the Beta machine-model work (owner, 2026-12-07; "7200/70" in D11E4's own list = 7200/75).
# name -> (emulated machine, cpu, MHz, maximum RAM in MB the model supports, Apple's official maximum).
# Maximums from published specifications (STRONGLY SUPPORTED); AV/DOS cards are not emulated, so those
# models run as their base board. Gestalt 'mach' comes from GestaltHardware (compatible + clock).
MODEL_PROFILES: dict[str, tuple[str, str, float, int, int]] = {
    "6100/60": ("pm6100", "601", 60, 264, 72), "6100/60 AV": ("pm6100", "601", 60, 264, 72),
    "6100/66": ("pm6100", "601", 66, 264, 72), "6100/66 AV": ("pm6100", "601", 66, 264, 72),
    "6100/66 DOS": ("pm6100", "601", 66, 264, 72),
    "Performa 6110CD": ("pm6100", "601", 60, 136, 72), "Performa 6112CD": ("pm6100", "601", 60, 136, 72),
    "Performa 6115CD": ("pm6100", "601", 60, 136, 72), "Performa 6117CD": ("pm6100", "601", 60, 136, 72),
    "Performa 6118CD": ("pm6100", "601", 60, 136, 72),
    "7100/66": ("pm7100", "601", 66, 136, 136), "7100/66 AV": ("pm7100", "601", 66, 136, 136),
    "7100/80": ("pm7100", "601", 80, 136, 136), "7100/80 AV": ("pm7100", "601", 80, 136, 136),
    "8100/80": ("pm8100", "601", 80, 264, 264), "8100/100": ("pm8100", "601", 100, 264, 264),
    "8100/100 AV": ("pm8100", "601", 100, 264, 264), "8100/110": ("pm8100", "601", 110, 264, 264),
    "7200/75": ("pm7200", "601", 75, 512, 512), "7200/90": ("pm7200", "601", 90, 512, 512),
    "7500/100": ("pm7500", "601", 100, 1024, 1024),
    "8500/120": ("pm8500", "604", 120, 1024, 512),
    "9500/120": ("pm9500", "604", 120, 1536, 1536), "9500/132": ("pm9500", "604", 132, 1536, 1536),
}

# DingusPPC CPU option per machine family (pm7200 accepts 601/750; TNT 601/604/604e/750).
DEFAULT_CPU = {"pm8500": "604", "pm9500": "604", "pmg3dt": "750"}


def pdm_ram_bank_args(ram_mb: int) -> list[str]:
    """PDM boards (pm6100/pm7100/pm8100): 8 MB on the board plus SIMMs (each SIMM <= 32 MB in its own
    64 MB window, up to 8 windows, dingusppc_copland.patch). ram_mb is the SIMM total; 128 (64 + 64,
    136 MB in all, the real 7100/80 maximum) is the verified 7100 configuration. 16 + 16 stops in the
    loader ("Fatal Error #14 ... permanent pool"). Other totals (2026-12-07): one bank for 8..128 MB,
    two equal banks for 256 MB (264 MB in all, the 8100 maximum)."""
    mapping = {
        64: ["--rambank1_size", "32", "--rambank2_size", "32"],
        128: ["--rambank1_size", "64", "--rambank2_size", "64"],
        256: ["--rambank1_size", "128", "--rambank2_size", "128"],
    }
    if ram_mb in mapping:
        return mapping[ram_mb]
    if ram_mb in (2, 4, 8, 16, 32):
        return ["--rambank1_size", str(ram_mb)]
    if ram_mb == 0:
        return []
    if ram_mb // 2 in (2, 4, 8, 16, 32, 64, 128) and ram_mb % 2 == 0:   # DingusPPC: two equal banks
        return ["--rambank1_size", str(ram_mb // 2), "--rambank2_size", str(ram_mb // 2)]
    raise ValueError(f"Unsupported PDM SIMM total {ram_mb} MB (one bank of 2..32 MB or two equal banks "
                     f"of 2..128 MB)")


def tnt_ram_bank_args(ram_mb: int, machine: str) -> list[str]:
    """pm7200/pm8500/pm9500 (and pm7500 above 256 MB): fill banks of up to 128 MB from rambank1.
    Bank sizes allowed by DingusPPC: 4, 8, 16, 32, 64, 128 MB."""
    if machine == "pm7500" and ram_mb <= 256:
        return ram_mb_to_bank_args(ram_mb)
    banks = {"pm7200": 4, "pm7500": 12, "pm8500": 12, "pm9500": 12}[machine]
    out, left, n = [], ram_mb, 1
    while left > 0:
        if n > banks:
            raise ValueError(f"{ram_mb} MB does not fit {machine}'s {banks} DingusPPC banks")
        sz = next(x for x in (128, 64, 32, 16, 8, 4) if x <= left)
        out += [f"--rambank{n}_size", str(sz)]
        left -= sz
        n += 1
    return out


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


def gossamer_ram_bank_args(ram_mb: int) -> list[str]:
    """pmg3dt (Beige G3, three DIMM slots): the pm7500 mapping up to 256 MB, then 256 MB DIMMs from slot 1
    (512 = 256 + 256, 768 = 3 x 256, the real machine's maximum; added 2026-12-07 for F-28)."""
    if ram_mb <= 256:
        return ram_mb_to_bank_args(ram_mb)
    if ram_mb in (512, 768):
        out: list[str] = []
        for n in range(1, ram_mb // 256 + 1):
            out += [f"--rambank{n}_size", "256"]
        return out
    raise ValueError(f"Unsupported pmg3dt ram_mb={ram_mb}; supported: 16..256 as pm7500, 512, 768")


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


SCREEN_SIZE = (640, 480)   # the guest screen of every machine here
CURSOR_LAG_WAIT = 1.5   # seconds seek_pointer gives a guest that lags before it searches the whole screen


def check_pointer_target(x: int, y: int, screen: tuple[int, int] = SCREEN_SIZE) -> None:
    """A pointer target off the screen is an error in the test's script: the window would clamp it silently and
    the click or drag would land somewhere else."""
    if not (0 <= x < screen[0] and 0 <= y < screen[1]):
        raise ValueError(f"pointer target ({x},{y}) is outside the screen 0..{screen[0] - 1} x 0..{screen[1] - 1}")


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
    white_ratio = sum(1 for r, g, b in all_px if r > 245 and g > 245 and b > 245) / max(1, len(all_px))

    if midgray_top >= 0.85 and midgray_border >= 0.85 and picasso_blue >= 0.35 and bright_top <= 0.05:
        status = "SAD_MAC_HALT"
    elif black_ratio >= 0.95:
        status = "BLACK_SCREEN_HALT"
    elif white_ratio >= 0.95:
        status = "WHITE_SCREEN_HALT"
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
            "white_ratio": round(white_ratio, 3),
        },
    }


def detect_framebuffer_freeze(prev_fb: dict[str, Any], cur_fb: dict[str, Any]) -> bool:
    """Return True if two consecutive post-action framebuffers are byte-for-byte identical."""
    return bool(prev_fb.get("frame_sha16")) and prev_fb.get("frame_sha16") == cur_fb.get("frame_sha16")


def classify_llnub_events(
    events: list[dict[str, Any]],
    fb_faults: list[dict[str, Any]] | None = None,
    count_known_benign: bool = False,
) -> tuple[str, list[dict[str, Any]]]:
    """Separate task exceptions (0x044d TaskHalted), PrintfMsg/DebugStr halts (0x0451),
    and pre-LLNub framebuffer halts (SAD_MAC_HALT / BLACK_SCREEN_HALT / NO_MENU_BAR_STALL).

    0x044c is TaskCreated, not an exception (Power Mac Debugger 2.1d13 TNub::HandleNubPacket,
    D11E4; see LLNUB_NOTIFICATION_NAMES). It was wrongly counted as fatal before 2026-11-30;
    no retained run ever recorded one.
    """
    fatal = [e for e in events if e["type_hex"] == "0x044d"]
    asserts = [e for e in events if e["type_hex"] == "0x0451"
               and (count_known_benign or not e.get("known_benign"))]
    serial = [e for e in events if e["type_hex"] == "0xFFFE"]   # emulator stopped reading serial
    fb_list = list(fb_faults or [])
    if fatal:
        return "FATAL_EXCEPTION", fatal + asserts + serial + fb_list
    if asserts:
        return "DEBUG_ASSERT_HALT", asserts + serial + fb_list
    if serial:
        return "SERIAL_SEND_TIMEOUT", serial + fb_list
    if fb_list:
        statuses = {f.get("status") for f in fb_list}
        if "SAD_MAC_HALT" in statuses:
            return "SAD_MAC_HALT", fb_list
        if "BLACK_SCREEN_HALT" in statuses:
            return "BLACK_SCREEN_HALT", fb_list
        if "WHITE_SCREEN_HALT" in statuses:
            return "WHITE_SCREEN_HALT", fb_list
        if "FRAMEBUFFER_FREEZE" in statuses:
            return "FRAMEBUFFER_FREEZE", fb_list
        return "NO_MENU_BAR_STALL", fb_list
    return "SURVIVED", []


def frame_saturation(png_path: Path) -> float:
    """Mean chroma (max(R,G,B) - min(R,G,B), scaled to 0..1) of a captured frame.
    A Monitors CP "Grays" depth renders every pixel neutral, so this drops to ~0.0;
    the Copland desktop pattern in "Colors" is strongly saturated."""
    from PIL import Image

    im = Image.open(png_path).convert("RGB").resize((160, 120))
    px = list(im.getdata())
    return round(sum(max(p) - min(p) for p in px) / (255.0 * len(px)), 4)


def _ramp_levels(row: list, band: int) -> tuple[int, str]:
    """(distinct values, kind) of one band of the colour strip: kind "colour" (only channel `band` lit) or
    "grey"; (0, "") if the row is not the panel's ramp, black at the left to full at the right, in one of the
    two. Up to 16 columns may differ: the mouse pointer can lie over the strip."""
    n = len(row)
    fits = [p for x, p in enumerate(row) if abs(max(p) - x * 255 // (n - 1)) <= 40]
    colour = [p for p in fits if all(p[c] <= 40 for c in range(3) if c != band)]
    grey = [p for p in fits if max(p) - min(p) <= 8]
    for good, kind in ((colour, "colour"), (grey, "grey")):
        if len(good) >= n - 16:
            return len(set(good)), kind
    return 0, ""


def colour_strip_levels(png_path: Path) -> list[int]:
    """Distinct values in the red, green and blue ramps of the "Sounds & Monitors" colour strip (the panel's
    content is at 104,60): 16 each at 256 colours, 32 at Thousands, more at Millions; in Grays the three are
    grey ramps. A band that is not that ramp in its one channel gives 0, so that a coloured
    picture behind does not count; fewer than 10 means that the panel is not on screen (or Black & White).
    Positions from source/copland/system/sounds_monitors.c."""
    from PIL import Image

    im = Image.open(png_path).convert("RGB")
    bands = [_ramp_levels([im.getpixel((143 + x, 60 + 162 + 1 + band * 5 + 2)) for x in range(140)], band)
             for band in range(3)]
    if len({kind for _, kind in bands}) != 1:
        return [0, 0, 0]
    return [levels for levels, _ in bands]


def colour_strip_saturation(png_path: Path) -> float:
    """Mean chroma (0..1) of the "Sounds & Monitors" colour strip alone, so that what lies behind the panel
    does not count: ~0.0 in Grays, ~0.5 in Colors."""
    from PIL import Image

    px = list(Image.open(png_path).convert("RGB").crop((143, 223, 283, 238)).getdata())
    return round(sum(max(p) - min(p) for p in px) / (255.0 * len(px)), 4)


# The left part of the menu bar (File, Edit, View and the milestone menu); the Apple menu, where the pointer
# rests, is left out.
FINDER_MENU_BOX = (40, 1, 240, 18)
# Places that are the Finder's when another program's window is in front: the strip of a Finder window left of a
# centred window, then the desktop right of it.
FINDER_CLICK_POINTS = ((14, 140), (632, 300), (14, 250))


def finder_menu_difference(reference_png: Path, png_path: Path) -> float:
    """Share of the menu bar's pixels that differ clearly from the reference picture's (the boot desktop of the
    same run, so no menu name is written down here). The Finder's own bar gives ~0.0; the bars of GXSlidemaster
    and of "Sounds & Monitors" give more than 0.1."""
    from PIL import Image, ImageChops

    a, b = (Image.open(p).convert("L").crop(FINDER_MENU_BOX) for p in (reference_png, png_path))
    px = list(ImageChops.difference(a, b).getdata())
    return sum(1 for v in px if v > 60) / len(px)


def finder_in_front(reference_png: Path, png_path: Path) -> bool:
    return finder_menu_difference(reference_png, png_path) < 0.02


def about_window_filled(png_path: Path) -> bool:
    """True when "About This Macintosh" is on screen with its memory figures: its title bar, and text below the
    name and version block (the empty window has only its scroll bar there)."""
    from PIL import Image

    im = Image.open(png_path).convert("L")
    title = sum(1 for v in im.crop((130, 60, 495, 75)).getdata() if v < 80)
    text = sum(1 for v in im.crop((130, 130, 495, 222)).getdata() if v < 80)
    return 400 <= title <= 800 and text >= 1500


def sounds_monitors_depth_point(machine: str, depth: str) -> tuple[int, int]:
    """Where to click for a depth in the panel's list: "Black & White", "4", "16" (Power Mac 7100 family only),
    "256", "Thousands", "Millions"."""
    rows = ["Black & White", "256", "Thousands", "Millions"]
    if machine in ("pm6100", "pm7100", "pm8100"):
        rows[1:1] = ["4", "16"]
    return 104 + 140, 60 + 85 + 1 + rows.index(depth) * 12 + 6


def psmotherboard_accepts_gossamer(img_path: Path) -> bool:
    """True if the image's PSMotherboard carries the G3 identity patch (option B, owner 2026-12-08:
    b2s_golden_patcher install_psmotherboard_gossamer_compatible), i.e. accepts the Beige G3's own root
    "compatible" ("AAPL,Gossamer"). D11E4's own PSMotherboard has no such string; older images need the
    shim's LEGACY-ROOT-7200 block. Reads the image without writing it."""
    sys.path.insert(0, str(REPO_ROOT / "tools/image-analysis"))
    import b2s_golden_patcher as gp  # noqa: E402

    img = img_path.read_bytes()
    vol = gp.parse_hfs_volume(img)
    _, files = gp._parse_catalog_raw(gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    try:
        ent = gp._find_catalog_file(files, gp.PSMOTHERBOARD_PATH)
    except ValueError:
        return False
    return gp.PSMOTHERBOARD_GOSSAMER_NAME in bytes(gp.read_fork(img, vol, ent.d_exts, ent.d_lg_len))


def gossamer_shim_lines(shim: Path, keep_legacy_root: bool) -> list[str]:
    """The shim's Forth lines without comments; drops the LEGACY-ROOT-7200 block unless keep_legacy_root."""
    out: list[str] = []
    skipping = False
    for raw in shim.read_text(encoding="utf-8").splitlines():
        ln = raw.strip()
        if ln.startswith("\\ BEGIN LEGACY-ROOT-7200"):
            skipping = not keep_legacy_root
            continue
        if ln.startswith("\\ END LEGACY-ROOT-7200"):
            skipping = False
            continue
        if ln and not ln.startswith("\\") and not skipping:
            out.append(ln)
    return out


def hfs_catalog_summary(img_path: Path) -> dict[str, Any]:
    """Read the guest volume's MDB counters and Catalog B-tree from a (stopped) scratch image.

    Returns the MDB counters that prove create/delete activity even after deletion
    (drNxtCNID only ever grows) plus every catalog path (":"-joined) for name lookups.
    """
    sys.path.insert(0, str(REPO_ROOT / "tools/image-analysis"))
    import b2s_golden_patcher as gp  # noqa: E402

    img = img_path.read_bytes()
    vol = gp.parse_hfs_volume(img)
    mdb = vol.mdb_bytes
    out: dict[str, Any] = {
        "next_cnid": struct.unpack(">I", mdb[30:34])[0],
        "free_blocks": struct.unpack(">H", mdb[34:36])[0],
        "file_count": struct.unpack(">I", mdb[84:88])[0],
        "dir_count": struct.unpack(">I", mdb[88:92])[0],
        "write_count": struct.unpack(">I", mdb[70:74])[0],
    }
    try:
        ct = gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz)
        dirs, files = gp._parse_catalog_raw(ct)
    except ValueError as exc:  # catalog grew into the extents-overflow file
        out["catalog_error"] = str(exc)
        out["paths"] = []
        return out

    def dir_path(dir_id: int) -> str:
        parts, seen, cur = [], set(), dir_id
        while cur in dirs and cur not in seen and cur > 1:
            seen.add(cur)
            par, name = dirs[cur]
            parts.append(name)
            cur = par
        return ":".join(reversed(parts))

    paths = sorted({f.path for f in files} | {dir_path(d) for d in dirs})
    out["paths"] = paths
    return out


RUNTIME_OVERRIDES: dict[str, Any] = {}

# Run provenance (review 2026-12-10): every report records what was tested, by content, because the
# golden image paths are reused at every promotion and a path alone no longer identifies an image.
DINGUS_PATCH = REPO_ROOT / "tools/scripts/dingusppc_copland.patch"


def sha256_file(path: Path | str | None, chunk: int = 1 << 20) -> str | None:
    """SHA-256 of a file, or None when it does not exist."""
    if path is None or not Path(path).is_file():
        return None
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(chunk), b""):
            h.update(block)
    return h.hexdigest()


def compress_verified(path: Path) -> Path:
    """Post-run disk retention (2026-12-11): path -> path.zst (zstd -12 --long=27). The original is removed
    only after `zstd -t` passes and the frame's decompressed size equals the original's; unpack with
    `zstd -d --long=27 FILE.zst`. Raises (original kept) on any failure."""
    path = Path(path)
    out = path.with_name(path.name + ".zst")
    subprocess.run(["zstd", "-q", "-f", "-12", "--long=27", "-T2", str(path), "-o", str(out)], check=True)
    subprocess.run(["zstd", "-q", "-t", "--long=27", str(out)], check=True)
    listing = subprocess.run(["zstd", "-l", "-v", str(out)], capture_output=True, text=True).stdout
    sizes = [ln for ln in listing.splitlines() if ln.startswith("Decompressed Size:")]
    if not sizes or not sizes[0].replace(",", "").endswith(f"({path.stat().st_size} B)"):
        raise RuntimeError(f"{out.name}: decompressed size does not match {path.stat().st_size} B")
    path.unlink()
    return out


def retain_disk(path: Path, keep: bool) -> dict | None:
    """Post-run disk retention: keep (compressed, see compress_verified) or delete one disk image; returns the
    record for the run's report (SHA-256 of the uncompressed file), or None when there is no such file.
    Never raises: on an error the disk stays where it is and the record says why."""
    path = Path(path)
    if not path.is_file():
        return None
    rec: dict = {"disk": str(path), "sha256": sha256_file(path), "size": path.stat().st_size}
    try:
        if keep and shutil.which("zstd"):
            rec["kept"] = str(compress_verified(path))
        elif keep:
            rec["kept"], rec["note"] = str(path), "zstd not found: kept uncompressed"
        else:
            path.unlink()
            rec["deleted"] = True
    except Exception as exc:
        rec["error"] = f"{type(exc).__name__}: {exc}"
    return rec


def emulator_supports_frame_env(binary: Path | str) -> bool:
    """True when the emulator binary honours COPLAND_FRAME_BMP (the name is a string literal in the binary)."""
    try:
        with open(binary, "rb") as f:
            return b"COPLAND_FRAME_BMP" in f.read()
    except OSError:
        return False


def copy_with_sha256(src: Path, dst: Path, chunk: int = 8 << 20) -> str:
    """Copy src to dst and return the SHA-256 of the bytes copied (one read of the source)."""
    h = hashlib.sha256()
    with open(src, "rb") as fi, open(dst, "wb") as fo:
        for block in iter(lambda: fi.read(chunk), b""):
            h.update(block)
            fo.write(block)
    return h.hexdigest()


def git_provenance(repo: Path = REPO_ROOT) -> dict[str, Any]:
    """Commit, branch and whether tracked files differ from it; None fields outside a git checkout."""
    def git(*args: str) -> str | None:
        try:
            r = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, timeout=10)
        except (OSError, subprocess.TimeoutExpired):
            return None
        return r.stdout.strip() if r.returncode == 0 else None

    status = git("status", "--porcelain", "--untracked-files=no")
    return {"commit": git("rev-parse", "HEAD"), "branch": git("rev-parse", "--abbrev-ref", "HEAD"),
            "dirty": None if status is None else bool(status)}


def run_provenance(image: Path, rom: Path, emulator: Path, image_sha256: str | None = None) -> dict[str, Any]:
    """What a run tested: disk image, ROM and emulator by SHA-256, plus the repository state."""
    return {
        "schema": 1,
        "image": str(image),
        "image_sha256": image_sha256 or sha256_file(image),
        "rom": str(rom),
        "rom_sha256": sha256_file(rom),
        "emulator": str(emulator),
        "emulator_sha256": sha256_file(emulator),
        "emulator_patch_sha256": sha256_file(DINGUS_PATCH),
        "git": git_provenance(),
        "recorded": time.strftime("%Y-%m-%d %H:%M:%S"),
    }


def add_common_stress_args(ap: Any) -> None:
    """Register shared machine/image/NVRAM overrides on a stress runner CLI parser."""
    ap.add_argument("--machine", default="pm7500", choices=ALL_MACHINES, help="Target DingusPPC machine")
    ap.add_argument("--golden-img", type=Path, default=None, help="Override golden/scratch-source disk image")
    ap.add_argument("--ram-mb", type=int, default=None, help="Override guest RAM size (MB) for all selected tests")
    ap.add_argument("--nvram-seed", type=Path, default=None, help="Optional OF nvram.bin seed path")
    ap.add_argument("--desktop-wait", type=float, default=None, help="Override post-go boot wait seconds")
    ap.add_argument(
        "--auto-continue-llnub",
        action="store_true",
        help="Send LLNub cmd=105 Continue after 0x0451 DebugStr events (still recorded in telemetry)",
    )
    ap.add_argument(
        "--decline-task-exceptions",
        action="store_true",
        help="Pass 0x044d TaskHalted first-chance reports on to the task's own exception handler "
        "(B3 CST suite; events still recorded). Mechanism: --task-exception-reply",
    )
    ap.add_argument(
        "--count-known-benign-asserts",
        action="store_true",
        help="Count the triaged KNOWN_BENIGN_PRINTF messages as DEBUG_ASSERT_HALT faults and do not "
        "auto-continue them (pre-2026-11-30 behaviour)",
    )
    ap.add_argument(
        "--capture-assert-context",
        metavar="REGEX",
        default=None,
        help="While a 0x0451 PrintfMsg matching REGEX holds its task halted (needs "
        "--auto-continue-llnub), read registers, walk the stack and look up symbols over the nub "
        "before sending Continue (assert triage; see llnub_inspect.py). Max 8 captures per session.",
    )
    ap.add_argument(
        "--task-exception-reply",
        choices=["propagate", "decline"],
        default=None,
        help="How --decline-task-exceptions hands a fault to the task: 'propagate' = ACK + op 105 "
        "Continue with final W=1 (Power Mac Debugger's 'Propagate Exception'; default since F-23) or "
        "'decline' = legacy seq-matched type-0 reply (-27139)",
    )


def apply_common_stress_args(args: Any) -> None:
    """Apply parsed CLI overrides for all StressEnvConfig instances in this process."""
    RUNTIME_OVERRIDES.clear()
    RUNTIME_OVERRIDES["machine"] = args.machine
    if args.golden_img is not None:
        RUNTIME_OVERRIDES["golden_img"] = args.golden_img
    if args.ram_mb is not None:
        RUNTIME_OVERRIDES["ram_mb"] = args.ram_mb
    if args.nvram_seed is not None:
        RUNTIME_OVERRIDES["nvram_seed"] = args.nvram_seed
    if args.desktop_wait is not None:
        RUNTIME_OVERRIDES["desktop_wait_sec"] = args.desktop_wait
    if args.auto_continue_llnub:
        RUNTIME_OVERRIDES["auto_continue_llnub"] = True
    if getattr(args, "decline_task_exceptions", False):
        RUNTIME_OVERRIDES["decline_task_exceptions"] = True
    if getattr(args, "task_exception_reply", None):
        RUNTIME_OVERRIDES["task_exception_reply"] = args.task_exception_reply
    if getattr(args, "count_known_benign_asserts", False):
        RUNTIME_OVERRIDES["count_known_benign_asserts"] = True
    if getattr(args, "capture_assert_context", None):
        RUNTIME_OVERRIDES["capture_assert_context"] = args.capture_assert_context


@dataclass
class StressEnvConfig:
    run_name: str
    ram_mb: int = 128
    cpu: str = "601"
    machine: str = "pm7500"
    display: str = field(default_factory=default_display)   # $COPLAND_EMU_DISPLAY, else ":45"
    desktop_wait_sec: float = 45.0
    env_root: Path = field(default_factory=lambda: DEFAULT_ENV_ROOT)
    golden_img: Path = field(default_factory=lambda: DEFAULT_GOLDEN_IMG)
    ofpt_script: Path = field(default_factory=lambda: DEFAULT_OFPT_SCRIPT)
    gossamer_shim: Path = field(default_factory=lambda: DEFAULT_GOSSAMER_SHIM)
    dingus_bin: Path = field(default_factory=lambda: DEFAULT_DINGUS_BIN)
    rom_path: Path | None = None
    cpu_mhz: float | None = None            # DingusPPC --cpu-mhz (clock-speed emulation, 2026-12-07)
    nvram_seed: Path | None = None
    auto_continue_llnub: bool = False
    # First-chance task exceptions reach the LL nub as a 0x044d TaskHalted transaction
    # (RunExceptionHandler -> SendExceptionToDebugger -> TLLNub::HandleException). An ACK makes the
    # nub hold the task for debugger commands (B2-S default: the halt is the failure signature); a
    # Continue resumes at the faulting PC (re-executes it). When this is set the host instead hands the
    # exception to the task's own exception handler, by task_exception_reply:
    #  "propagate" (default, F-23 harness work): ACK + op 105 Continue with final W=1, exactly what
    #    Power Mac Debugger 2.1d13 sends for "Propagate Exception". KernelCore TLLNub::Continue
    #    (code+0x30f8c) stores W in a nub global; LLNubMain (code+0x30108..0x3013c) then replies and
    #    returns 0 ("not handled") instead of LLExit + 1. SetLLContinue ignores the task/process
    #    fields, so zeros are valid. VERIFIED 2026-11-30 by disassembly (KernelCore SHA 8181a099).
    #  "decline" (legacy): a seq-matched non-ACK reply; DoNubTransaction fails (-27139) and the
    #    debugger is treated as declining. VERIFIED 2026-11-30 on pm7500 and pmg3dt.
    decline_task_exceptions: bool = False
    task_exception_reply: str = "propagate"
    # Regex on 0x0451 text: capture the halted context (registers, back chain, symbols) before
    # Continue. None = off. See llnub_inspect.NubInspector.
    capture_assert_context: str | None = None
    # Count KNOWN_BENIGN_PRINTF messages as faults and leave them halted in strict mode (pre-triage
    # behaviour). Default: record them, continue them, and leave them out of the verdict.
    count_known_benign_asserts: bool = False
    capture_assert_max: int = 8
    # Regex on 0x0451 text that arms capture of the next capture_halts_max 0x044d TaskHalted
    # contexts (registers, back chain, symbols) before they are answered. None = off.
    capture_halts_after: str | None = None
    capture_halts_max: int = 6
    # Extra (address, length) reads added to every capture, e.g. the 68K vector table.
    capture_reads: tuple[tuple[int, int], ...] = ()
    capture_pc_window: int = 0              # also read this many bytes centred on the halted PC (and LR)
    # (gpr, offset, length): read length bytes at GPR[gpr] + offset of the halted context (68K dissection:
    # the emulator keeps 68K registers in GPRs, so this reads the 68K code/stack/frames as they were).
    capture_reg_reads: tuple[tuple[int, int, int], ...] = ()
    capture_frame_code: int = 0             # also read this many bytes centred on each back-chain frame's saved LR
    capture_symbols: tuple[int, ...] = ()   # also look up the embedded symbol at each of these addresses
    capture_resource_chain: bool = False    # walk the halted context's Resource Manager map chain (F-24)
    # Optional callable(session) run at the Open Firmware "0 >" prompt, before any boot words are
    # sent (B3 CST firmware tests). It must leave the firmware at the "0 >" prompt.
    pre_boot_hook: Any = None
    keep_scratch: bool = False
    wipe_nvram: bool = False

    def __post_init__(self) -> None:
        for k, v in RUNTIME_OVERRIDES.items():
            setattr(self, k, v)
        if self.machine == "pmg3dt":
            self.cpu = "750"
            if self.golden_img == DEFAULT_GOLDEN_IMG and "golden_img" not in RUNTIME_OVERRIDES:
                self.golden_img = DEFAULT_GOSSAMER_GOLDEN_IMG
        elif self.machine in PDM_MACHINES:
            self.cpu = "601"
            if self.golden_img == DEFAULT_GOLDEN_IMG and "golden_img" not in RUNTIME_OVERRIDES:
                self.golden_img = DEFAULT_PM7100_GOLDEN_IMG
        elif self.machine in DEFAULT_CPU and "cpu" not in RUNTIME_OVERRIDES:
            self.cpu = DEFAULT_CPU[self.machine]

    def resolved_rom_path(self) -> Path:
        if self.rom_path is not None:
            return self.rom_path
        if self.machine == "pm7100":
            return DEFAULT_PM7100_ROM_PATH
        if self.machine in PDM_MACHINES:
            return DEFAULT_PDM_ROM_PATH
        return DEFAULT_G3_ROM_PATH if self.machine == "pmg3dt" else DEFAULT_ROM_PATH


class CoplandStressSession:
    """Isolated single-boot DingusPPC session (pm7500, pmg3dt or pm7100) for standardized stress testing."""

    def __init__(self, cfg: StressEnvConfig):
        self.cfg = cfg
        ts = time.strftime("%Y%m%d_%H%M%S")
        # The run directory is created here, atomically (mkdir without exist_ok): two sessions started in the
        # same second with the same run name get "<name>" and "<name>_2" instead of sharing one directory.
        runs_dir = cfg.env_root / "runs"
        runs_dir.mkdir(parents=True, exist_ok=True)
        n = 1
        while True:
            cand = runs_dir / (f"{ts}_{cfg.run_name}" if n == 1 else f"{ts}_{cfg.run_name}_{n}")
            try:
                cand.mkdir()
                break
            except FileExistsError:
                n += 1
        self.run_dir = cand
        self.shots_dir = self.run_dir / "screenshots"
        self.scratch_img = self.run_dir / "scratch.img"
        self.sock_path = self.run_dir / "dingussocket"
        # Fallback screenshot file. An emulator that knows COPLAND_FRAME_BMP writes it into the run directory
        # (several emulators at once); an old binary only knows the fixed /tmp/frame.bmp (decided at boot).
        self.bmp_path = self.run_dir / "frame.bmp"
        self.native_g3_root: bool = False   # pmg3dt: image accepts the native root "compatible" (G3 option B)

        self.xproc: subprocess.Popen | None = None
        self.proc: subprocess.Popen | None = None
        self.sock: socket.socket | None = None
        self.wid: str = ""
        self.cur_x: int = 15
        self.cur_y: int = 15
        self.llnub_buf = bytearray()
        self._last_llnub_seq: int | None = None
        self._assert_captures = 0
        self._halt_capture_armed = False
        self._halt_captures = 0
        self._last_llnub_type: int | None = None
        self.events: list[dict[str, Any]] = []
        self._detailed_044d = 0
        self._recent_compact: deque[dict[str, Any]] = deque(maxlen=EVENT_044D_CONTEXT)
        self._redecoded_044d = 0
        self.finder_menu_ref: Path | None = None
        self._finder_checks = 0
        self.snapshots: list[dict[str, Any]] = []
        self.fb_faults: list[dict[str, Any]] = []
        self.boot_t0: float = 0.0
        self.provenance: dict[str, Any] = {}   # filled at boot (run_provenance)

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
        if self.cfg.wipe_nvram or self.cfg.machine in PDM_MACHINES:
            return   # PDM: the seeds are pm7500 files; the verified 7100 boots start without them
        if self.cfg.nvram_seed is not None and self.cfg.nvram_seed.exists():
            shutil.copyfile(self.cfg.nvram_seed, self.run_dir / "nvram.bin")
            pram_sibling = self.cfg.nvram_seed.parent / "pram.bin"
            if pram_sibling.exists():
                shutil.copyfile(pram_sibling, self.run_dir / "pram.bin")
        golden_dir = self.cfg.env_root / "golden"
        for base in ("nvram", "pram"):
            if (self.run_dir / f"{base}.bin").exists():
                continue
            ram_specific = golden_dir / f"{base}_{self.cfg.ram_mb}mb.bin"
            default_seed = golden_dir / f"{base}.bin"
            src = ram_specific if ram_specific.exists() else default_seed
            if src.exists():
                shutil.copyfile(src, self.run_dir / f"{base}.bin")

    def start_and_boot_desktop(self) -> bool:
        """Boot to the desktop. If anything raises, this session's emulator and Xvfb are shut down first: left
        running they would keep the run's slot scope alive (tools/scripts/emu_slot.sh)."""
        try:
            return self._start_and_boot_desktop()
        except BaseException:
            try:
                self.close()
            except Exception as exc:   # never hide the boot error
                print(f"[stress] shutdown after a failed boot also failed: {exc!r}", file=sys.stderr)
            raise

    def _start_and_boot_desktop(self) -> bool:
        self.shots_dir.mkdir(parents=True, exist_ok=True)
        if not self.cfg.golden_img.exists():
            raise FileNotFoundError(f"Golden image missing: {self.cfg.golden_img}")
        rom_path = self.cfg.resolved_rom_path()
        if not rom_path.exists():
            raise FileNotFoundError(f"ROM missing: {rom_path}")
        if self.cfg.machine == "pmg3dt":
            self.native_g3_root = psmotherboard_accepts_gossamer(self.cfg.golden_img)
        image_sha256 = copy_with_sha256(self.cfg.golden_img, self.scratch_img)
        self.provenance = run_provenance(self.cfg.golden_img, rom_path, self.cfg.dingus_bin, image_sha256)
        self._seed_nvram_files()
        if self.sock_path.exists():
            self.sock_path.unlink()
        if emulator_supports_frame_env(self.cfg.dingus_bin):
            self.bmp_path = self.run_dir / "frame.bmp"
        else:
            self.bmp_path = Path("/tmp/frame.bmp")   # legacy emulator: the fixed path, as before
        if self.bmp_path.exists():
            self.bmp_path.unlink()

        self.xproc = ensure_xvfb(self.cfg.display)
        env = os.environ.copy()
        env["DISPLAY"] = self.cfg.display
        env["COPLAND_FRAME_BMP"] = str(self.run_dir / "frame.bmp")   # ignored by an old emulator
        env.setdefault("SDL_AUDIODRIVER", "dummy")
        # Keep DingusPPC on the private Xvfb display. When launched from a Wayland desktop session,
        # SDL (sdl2-compat on Fedora 42+) prefers WAYLAND_DISPLAY, so the window opened on the host
        # desktop instead: xdotool found no "DingusPPC" window, move_to() became a no-op, and every
        # mouse-driven stress step silently did nothing.
        env.pop("WAYLAND_DISPLAY", None)
        env["SDL_VIDEODRIVER"] = "x11"

        if self.cfg.machine == "pmg3dt":
            cmd = [
                str(self.cfg.dingus_bin),
                "-m", "pmg3dt",
                "-b", str(rom_path),
                "-w", ".",
                "--hdd_img2", str(self.scratch_img),
                "--serial_backend", "socket",
                *gossamer_ram_bank_args(self.cfg.ram_mb),
                "--mon_id", "HiRes12-14in",
                "--swap-command-option",
                "--setenv", "auto-boot?=false",
                "--setenv", "input-device=ttya",
                "--setenv", "output-device=ttya",
                "-r",
            ]
        elif self.cfg.machine in OF105_MACHINES:
            cmd = [
                str(self.cfg.dingus_bin),
                "-m", self.cfg.machine,
                "--cpu", self.cfg.cpu,
                "-b", str(rom_path),
                "-w", ".",
                "--hdd_img", str(self.scratch_img),
                "--serial_backend", "socket",
                *tnt_ram_bank_args(self.cfg.ram_mb, self.cfg.machine),
                "--mon_id", "HiRes12-14in",
                "--swap-command-option",
                "--setenv", "auto-boot?=false",
                "--setenv", "input-device=ttya",
                "--setenv", "output-device=ttya",
                "-r",
            ]
        elif self.cfg.machine in PDM_MACHINES:
            cmd = [
                str(self.cfg.dingus_bin),
                "-m", self.cfg.machine,
                "-b", str(rom_path),
                "-w", ".",
                "--hdd_img", str(self.scratch_img),
                "--serial_backend", "socket",   # ESCC channel A: the TLLNub
                *pdm_ram_bank_args(self.cfg.ram_mb),
                "--mon_id", "HiRes12-14in",
                "--swap-command-option",
                "-r",
            ]
        else:
            raise ValueError(f"Unsupported machine {self.cfg.machine!r}")
        if self.cfg.cpu_mhz:
            cmd[1:1] = ["--cpu-mhz", f"{self.cfg.cpu_mhz:g}"]
        if self.cfg.machine in PCI_DISPLAY_CARD:
            cmd[1:1] = list(PCI_DISPLAY_CARD[self.cfg.machine])
            shutil.copyfile(ensure_mach64_standin_rom(), self.run_dir / MACH64_ROM_NAME)

        self.proc = subprocess.Popen(
            cmd,
            cwd=str(self.run_dir),
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=open(self.run_dir / "emu_stderr.log", "wb"),   # DingusPPC logs to dingusppc.log; this
        )                                                            # keeps only what it prints to stderr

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

        if self.cfg.machine in NO_OPEN_FIRMWARE_MACHINES:
            pass   # no firmware prompt and no boot words: the ROM boots the disk on its own
        else:
            pbuf = self.drain(12.0, stop_pat=b"0 > ", handle_llnub=False)
            if b"0 > " not in pbuf:
                return False
            if self.cfg.pre_boot_hook is not None:
                self.cfg.pre_boot_hook(self)

        if self.cfg.machine in NO_OPEN_FIRMWARE_MACHINES:
            pass
        elif self.cfg.machine == "pmg3dt":
            shim_lines = gossamer_shim_lines(self.cfg.gossamer_shim, keep_legacy_root=not self.native_g3_root)
            for ln in shim_lines:
                self.send_bytes((ln + "\r").encode("ascii"), 0.002)
                if ln == "go":
                    break
                wait_s = 4.0 if ln.startswith("load ") else 0.15
                self.drain(wait_s, stop_pat=b"0 > ", handle_llnub=False)
        else:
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
        try:
            for i in range(0, len(data), 8):
                self.sock.sendall(data[i : i + 8])
                if delay:
                    time.sleep(delay)
        except (TimeoutError, BlockingIOError) as exc:
            # The emulator stopped draining its serial socket (observed while Copland reprograms
            # the display after Monitors CP "Grays"). Record it as a fault instead of crashing the
            # whole session, so the run still produces a report.
            self.events.append({
                "t": round(time.time() - self.boot_t0, 2) if self.boot_t0 else 0.0,
                "type_hex": "0xFFFE",
                "status": "SERIAL_SEND_TIMEOUT",
                "detail": f"{type(exc).__name__}: {len(data)} B send blocked > 5 s",
            })
        finally:
            self.sock.setblocking(False)

    def _capture_assert_context(self, pay: bytes) -> dict[str, Any]:
        """Read the halted context behind a 0x0451 before it is continued (assert triage)."""
        from llnub_inspect import NubInspector, parse_0451_header

        hdr = parse_0451_header(pay)
        ins = NubInspector(self)
        try:
            bt = ins.backtrace(hdr.get("process_id") or bytes(16))
        except Exception as exc:  # never let triage break a run
            bt = {"error": f"{type(exc).__name__}: {exc}"}
        if self.cfg.capture_reads and "process_id" in bt and "error" not in bt:
            pid = bytes.fromhex(bt["process_id"])
            reads = {}
            for entry in self.cfg.capture_reads:
                # (addr, n) reads n bytes at addr; (addr, n, [off, ...]) first follows a pointer chain:
                # for each off, p = u32 at p, then p += off (e.g. (0x904, 4, [0, 0]) reads **CurrentA5).
                addr, n = entry[0], entry[1]
                key = f"0x{addr:08x}"
                for off in (entry[2] if len(entry) > 2 else ()):
                    ptr = ins.read_memory(pid, addr, 4)
                    if ptr is None or len(ptr) != 4:
                        addr = None
                        break
                    addr = struct.unpack(">I", ptr)[0] + off
                    key += f"->0x{addr:08x}"
                data = ins.read_memory(pid, addr, n) if addr is not None else None
                reads[key] = data.hex() if data is not None else None
            bt["reads"] = reads
        if self.cfg.capture_reg_reads and "process_id" in bt and "error" not in bt and bt.get("gpr"):
            pid = bytes.fromhex(bt["process_id"])
            reg_reads = {}
            for reg, off, n in self.cfg.capture_reg_reads:
                a = (int(bt["gpr"][reg], 16) + off) & 0xFFFFFFFF
                data = ins.read_memory(pid, a, n)
                reg_reads[f"r{reg}{off:+#x}=0x{a:08x}"] = data.hex() if data is not None else None
            bt["reg_reads"] = reg_reads
        if self.cfg.capture_frame_code and "process_id" in bt and "error" not in bt:
            pid = bytes.fromhex(bt["process_id"])
            n = self.cfg.capture_frame_code
            for fr in bt.get("frames") or []:
                lr = int(fr.get("saved_lr_in_frame") or "0", 16)
                if lr >= 0x1000:
                    data = ins.read_memory(pid, (lr & ~3) - n // 2, n)
                    fr["code_around_lr"] = data.hex() if data is not None else None
        if self.cfg.capture_symbols and "process_id" in bt and "error" not in bt:
            pid = bytes.fromhex(bt["process_id"])
            bt["symbols_extra"] = {f"0x{a:08x}": ins.symbol(pid, a) for a in self.cfg.capture_symbols}
        if self.cfg.capture_pc_window and "process_id" in bt and "error" not in bt:
            pid = bytes.fromhex(bt["process_id"])
            n = self.cfg.capture_pc_window
            win = {}
            for spr in (bt.get("spr_0x20_0x25") or [])[:2]:   # PC, LR
                a = (int(spr, 16) & ~3) - n // 2
                data = ins.read_memory(pid, a, n)
                win[f"0x{a:08x}"] = data.hex() if data is not None else None
            bt["pc_window"] = win
        if self.cfg.capture_resource_chain and "process_id" in bt and "error" not in bt:
            bt["resource_chain"] = self._walk_resource_chain(ins, bytes.fromhex(bt["process_id"]))
        bt["hdr_hex"] = hdr.get("hdr_hex")
        bt["nub_log"] = ins.log[:60]
        return bt

    @staticmethod
    def _walk_resource_chain(ins: Any, pid: bytes, want: tuple[bytes, int] = (b"txt#", 4000)) -> dict[str, Any]:
        """Walk TopMapHndl -> map -> next map (classic Resource Manager layout) in the halted context and
        report each map's refnum, attributes, type count and whether it holds resource `want`."""
        def rd(addr: int, n: int) -> bytes | None:
            return ins.read_memory(pid, addr, n)

        def u32(addr: int) -> int | None:
            b = rd(addr, 4)
            return struct.unpack(">I", b)[0] if b and len(b) == 4 else None

        def u16(addr: int) -> int | None:
            b = rd(addr, 2)
            return struct.unpack(">H", b)[0] if b and len(b) == 2 else None

        out: dict[str, Any] = {"TopMapHndl": u32(0xA50), "SysMapHndl": u32(0xA54), "SysMap": u16(0xA58),
                               "CurMap": u16(0xA5A), "maps": []}
        h = out["TopMapHndl"]
        for _ in range(48):
            if not h:
                break
            mp = u32(h)
            if not mp:
                out["maps"].append({"handle": f"0x{h:08x}", "error": "unreadable master pointer"})
                break
            head = rd(mp, 64)
            if not head or len(head) < 30:
                out["maps"].append({"handle": f"0x{h:08x}", "map": f"0x{mp:08x}", "error": "unreadable map"})
                break
            nxt, refnum, attrs, tlo = struct.unpack(">IhHH", head[16:26])
            ntypes = (u16(mp + tlo) or 0) + 1 if tlo else 0
            tl = rd(mp + tlo + 2, 8 * ntypes) if ntypes else b""
            has = False
            types = []
            for k in range(len(tl or b"") // 8):
                ty, cnt, roff = struct.unpack(">4sHH", tl[8 * k : 8 * k + 8])
                types.append(ty.decode("mac_roman", "replace"))
                if ty == want[0]:
                    refs = rd(mp + tlo + roff, 12 * (cnt + 1)) or b""
                    ids = [struct.unpack(">h", refs[12 * j : 12 * j + 2])[0] for j in range(len(refs) // 12)]
                    has = want[1] in ids
            out["maps"].append({"handle": f"0x{h:08x}", "map": f"0x{mp:08x}", "refnum": refnum,
                                "attrs": f"0x{attrs:04x}", "types": ntypes, "has_want": has,
                                "first_types": types[:12], "head_hex": head.hex()})
            h = nxt
        return out

    def _add_044d_detail(self, ev: dict[str, Any], pay: bytes) -> None:
        """Decode a 0x044d into its event, or store it compactly (see EVENT_044D_DETAIL). Full detail is kept
        for every fault that is not passed to the task's own handler and for every captured halt."""
        capture = self._halt_capture_armed and self._halt_captures < self.cfg.capture_halts_max
        if (not self.cfg.decline_task_exceptions or capture or self._detailed_044d < EVENT_044D_DETAIL
                or len(pay) < 14):
            self._detailed_044d += 1
            ev["decoded_044d"] = decode_044d_exception(pay)
            return
        ev["compact"] = True
        ev["exc_vector"] = f"0x{struct.unpack('>H', pay[8:10])[0]:04x}"
        ev["sub_code"] = f"0x{struct.unpack('>I', pay[10:14])[0]:08x}"
        ev["raw_hex"] = pay.hex()
        self._recent_compact.append(ev)

    def _redecode_recent_044d(self) -> None:
        """An unhandled exception is reported after its 0x044d: give the latest compact ones full detail."""
        while self._recent_compact and self._redecoded_044d < EVENT_044D_CONTEXT_MAX:
            ev = self._recent_compact.pop()
            ev["decoded_044d"] = decode_044d_exception(bytes.fromhex(ev.pop("raw_hex")))
            del ev["compact"], ev["exc_vector"], ev["sub_code"]
            self._redecoded_044d += 1

    def _handle_llnub_frame(self, dlen: int, pay: bytes) -> None:
        """Record one nub notification and answer it."""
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
            kb = known_benign_id(ev["msg"])
            if kb:
                ev["known_benign"] = kb
        elif ptype == 0x044d:
            self._add_044d_detail(ev, pay)
        # TNubPacket::DoNubTransaction (KernelCore code+0x4a680, D11E4) retransmits a
        # notification whose ACK has not arrived yet, ignores even-seq (host command)
        # packets while waiting, and FAILS with -27130 on a type-2 reply whose odd seq
        # differs from the request's. ACKing each retransmitted copy therefore leaves a
        # stale ACK queued that poisons the next transaction (its LLDebugStr then surfaces
        # as "Unhandled task exception ... kTrapException"). ACK and Continue each guest
        # sequence number exactly once. Verified 2026-11-30 (CST bring-up, pm7500).
        duplicate = seq == self._last_llnub_seq and ptype == self._last_llnub_type
        self._last_llnub_seq, self._last_llnub_type = seq, ptype
        if duplicate:
            ev["duplicate"] = True
        self.events.append(ev)
        if ptype == 0x0451 and not duplicate and re.search("Unhandled|PANIC", ev["msg"] or ""):
            self._redecode_recent_044d()
        if duplicate:
            return
        if (ptype == 0x0451 and self.cfg.capture_halts_after
                and re.search(self.cfg.capture_halts_after, ev.get("msg") or "")):
            self._halt_capture_armed = True
        if (ptype == 0x044d and self._halt_capture_armed
                and self._halt_captures < self.cfg.capture_halts_max):
            self._halt_captures += 1
            self.send_bytes(llnub_frame(seq, 0x0002))   # ACK first: the nub serves requests after it
            ev["halt_context"] = self._capture_assert_context(pay)
            if self.cfg.decline_task_exceptions:
                ev["declined_to_task_handler"] = True
                ev["task_exception_reply"] = "propagate"
                self.send_bytes(llnub_frame(seq + 1, 105, LLNUB_CONTINUE_PROPAGATE))
            return
        if ptype == 0x044d and self.cfg.decline_task_exceptions:
            ev["declined_to_task_handler"] = True
            ev["task_exception_reply"] = self.cfg.task_exception_reply
            if self.cfg.task_exception_reply == "decline":
                self.send_bytes(llnub_frame(seq, LLNUB_REPLY_DECLINE))
            else:
                self.send_bytes(llnub_frame(seq, 0x0002))
                self.send_bytes(llnub_frame(seq + 1, 105, LLNUB_CONTINUE_PROPAGATE))
            return
        self.send_bytes(llnub_frame(seq, 0x0002))  # paced: unpaced nub replies are dropped
        if (ptype == 0x0451 and self.cfg.auto_continue_llnub and self.cfg.capture_assert_context
                and self._assert_captures < self.cfg.capture_assert_max
                and re.search(self.cfg.capture_assert_context, ev.get("msg") or "")):
            self._assert_captures += 1
            ev["assert_context"] = self._capture_assert_context(pay)
        if ptype == 0x0451 and (self.cfg.auto_continue_llnub or (
                ev.get("known_benign") and not self.cfg.count_known_benign_asserts)):
            self.send_bytes(llnub_frame(seq + 1, 105, LLNUB_CONTINUE_RUN))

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
                        self._handle_llnub_frame(dlen, pay)
                if stop_pat and stop_pat in buf:
                    break
        return bytes(buf)

    def move_to(self, tx: int, ty: int, step: int = 4) -> None:
        check_pointer_target(tx, ty)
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

    def home_pointer(self) -> None:
        """Zero the guest/host cursor offset by clamping against the screen edges.

        DingusPPC forwards relative mouse motion, so the guest cursor keeps a drifting offset from
        the host pointer (Mac OS mouse acceleration; observed ~(+15, +23) px on pmg3dt). Sweeping
        the host pointer slowly to the bottom-right corner pins the guest there (removing any
        positive offset), and sweeping back to (0, 0) removes any negative one."""
        if not self.wid:
            return
        self._host_step_to(639, 479, step=8)
        self.drain(0.2, handle_llnub=True)
        self._host_step_to(0, 0, step=8)
        self.drain(0.3, handle_llnub=True)

    def _grab_frame(self):
        """Capture the DingusPPC window (640x480 guest framebuffer) as a PIL RGB image."""
        from PIL import Image

        tmp = self.run_dir / "_seek_grab.png"
        env = os.environ.copy()
        env["DISPLAY"] = self.cfg.display
        subprocess.run(["import", "-window", self.wid, str(tmp)], env=env, capture_output=True)
        return Image.open(tmp).convert("RGB")

    def _host_step_to(self, hx: int, hy: int, step: int = 2) -> None:
        """Move the host pointer in small (minimally accelerated) steps; cur_x/cur_y track the host."""
        cx, cy = self.cur_x, self.cur_y
        while cx != hx or cy != hy:
            cx += max(-step, min(step, hx - cx))
            cy += max(-step, min(step, hy - cy))
            xdo(self.cfg.display, "mousemove", "--window", self.wid, str(cx), str(cy))
            time.sleep(0.02)
        self.cur_x, self.cur_y = hx, hy

    def locate_cursor(self, nudge: int = 6, radius: int = 100) -> tuple[int, int] | None:
        """Find the guest cursor hotspot from three frames: before a small horizontal nudge (a),
        after it (b), and after undoing it (c).

        Cursor pixels differ a->b and b->c but are identical in a and c; animated content
        (GXSlidemaster auto-plays slides) also changes a->c, so it is masked out. Only a window
        of +/- `radius` px around the tracked host position is considered. The mask's bounding
        box starts at the arrow tip, which is where the cursor rests when this returns."""
        from PIL import ImageChops

        x0, y0 = max(0, self.cur_x - radius), max(0, self.cur_y - radius)
        region = (x0, y0, min(640, self.cur_x + radius), min(480, self.cur_y + radius))

        def changed(p, q):
            return ImageChops.difference(p, q).convert("L").point(lambda v: 255 if v > 40 else 0)

        a = self._grab_frame().crop(region)
        self._host_step_to(self.cur_x + nudge, self.cur_y, step=nudge)
        self.drain(0.25, handle_llnub=True)
        b = self._grab_frame().crop(region)
        self._host_step_to(self.cur_x - nudge, self.cur_y, step=nudge)   # undo the nudge
        self.drain(0.25, handle_llnub=True)
        c = self._grab_frame().crop(region)
        mask = ImageChops.multiply(ImageChops.multiply(changed(a, b), changed(b, c)),
                                   ImageChops.invert(changed(a, c)))
        box = mask.getbbox()
        if not box:
            return None
        return x0 + box[0], y0 + box[1]

    def seek_pointer(self, tx: int, ty: int, tol: int = 2, max_iter: int = 6) -> bool:
        """Closed-loop pointer placement: the guest cursor drifts from the host pointer (Mac OS
        mouse acceleration; observed ~(+15, +23) px on pmg3dt), so open-loop move_to() misses
        small targets such as menu titles. Returns True when within `tol` pixels.

        A cursor that is not found near the host pointer may lag far behind it (a busy host has not processed
        the events yet): wait a little and search the whole screen, and if that fails re-home and walk in
        again. Each such round counts as one of the max_iter tries."""
        check_pointer_target(tx, ty)
        if not self.wid:
            return False
        self.move_to(tx, ty)
        for _ in range(max_iter):
            pos = self.locate_cursor()
            if pos is None:
                self.drain(CURSOR_LAG_WAIT, handle_llnub=True)
                pos = self.locate_cursor(radius=max(SCREEN_SIZE))   # the window clips it: the whole screen
            if pos is None:
                self.home_pointer()
                self.move_to(tx, ty)
                continue
            ex, ey = tx - pos[0], ty - pos[1]
            if abs(ex) <= tol and abs(ey) <= tol:
                return True
            hx, hy = self.cur_x + ex, self.cur_y + ey
            if not (0 <= hx <= 639 and 0 <= hy <= 479):
                # target unreachable with the current offset: re-zero it, then walk in
                self.home_pointer()
                self.move_to(tx, ty)
                continue
            self._host_step_to(hx, hy)
            self.drain(0.2, handle_llnub=True)
        return False

    def seek_click(self, x: int, y: int, wait: float = 1.2, press_sec: float = 0.3) -> bool:
        """Closed-loop click (see seek_pointer) held for `press_sec`.

        A held press is used instead of an instantaneous click because an application busy in an
        animation loop (GXSlidemaster's auto-playing slideshow) misses quick clicks, e.g. on a
        background Finder window; a 1.5 s press reliably switches applications."""
        ok = self.seek_pointer(x, y)
        xdo(self.cfg.display, "mousedown", "1")
        self.drain(press_sec, handle_llnub=True)
        xdo(self.cfg.display, "mouseup", "1")
        self.drain(wait, handle_llnub=True)
        return ok

    def bring_finder_to_front(self) -> bool:
        """Make sure the Finder is the front program, judged by its menu bar as on this run's first picture (the
        boot desktop). Clicks up to three times on a place that is the Finder's; False if it still is not in
        front. A click is held 1.5 s: GXSlidemaster's slideshow misses quick ones."""
        for point in (*FINDER_CLICK_POINTS, None):
            self._finder_checks += 1
            shot = self.snapshot(f"finder_front_{self._finder_checks}")
            if self.finder_menu_ref is not None and finder_in_front(self.finder_menu_ref, shot):
                return True
            if point is not None:
                self.seek_click(*point, wait=3.0, press_sec=1.5)
        print("[STRESS] the Finder is not the front program after three tries")
        return False

    def open_by_name(self, text: str, wait: float) -> None:
        """Finder type-select + Cmd+O (keyboard-only; no pointer dependence)."""
        self.press_keys(text)
        self.drain(0.8, handle_llnub=True)
        self.cmd_key("o")
        self.drain(wait, handle_llnub=True)

    def open_sounds_monitors(self, hd_window_open: bool, wait: float = 10.0) -> bool:
        """Open the "Sounds & Monitors" control panel from the Finder by type-select: Copland HD (opened here
        unless its window is already the front one) -> Mac OS Folder -> Control Panels -> the panel. True when
        its colour strip is on screen. A disk from before the panel (the B2-S goldens) does not have it: pass
        --golden-img with a current golden."""
        if not hd_window_open:
            self.open_by_name("copland", 4.0)
        self.open_by_name("mac os f", 4.0)
        self.open_by_name("control p", 4.0)
        self.open_by_name("sounds", wait)
        shown = min(colour_strip_levels(self.snapshot("sounds_monitors_open"))) >= 10
        if not shown:
            print('[STRESS] "Sounds & Monitors" is not on screen: does this disk have it? (--golden-img)')
        return shown

    def menu_select(self, title_x: int, item_y: int, hold_sec: float = 0.8) -> bool:
        """Pull down the menu whose title is at (title_x, 10) and release on the item at item_y,
        using closed-loop placement on the title and slow vertical steps inside the menu."""
        check_pointer_target(title_x, item_y)
        ok = self.seek_pointer(title_x, 10)
        xdo(self.cfg.display, "mousedown", "1")
        self.drain(0.6, handle_llnub=True)
        self._host_step_to(self.cur_x, self.cur_y + (item_y - 10), step=1)
        self.drain(hold_sec, handle_llnub=True)
        xdo(self.cfg.display, "mouseup", "1")
        self.drain(0.5, handle_llnub=True)
        return ok

    def drag_menu(self, x1: int, y1: int, x2: int, y2: int, hold_sec: float = 0.8) -> None:
        check_pointer_target(x1, y1)
        check_pointer_target(x2, y2)   # before the button goes down
        self.move_to(x1, y1)
        xdo(self.cfg.display, "mousedown", "1")
        self.drain(0.8, handle_llnub=True)
        self.move_to(x2, y2, step=3)
        self.drain(hold_sec, handle_llnub=True)
        xdo(self.cfg.display, "mouseup", "1")

    def press_keys(self, text: str) -> None:
        for ch in text:
            # xdotool takes keysym names: it drops "@", "." and other punctuation given as the character
            # itself (XStringToKeysym returns 0 for them). The code point form works for any of them.
            ks = "space" if ch == " " else ch if ch.isalnum() else f"U{ord(ch):04X}"
            xdo(self.cfg.display, "key", ks)
            time.sleep(0.14)

    def cmd_key(self, ch: str) -> None:
        xdo(self.cfg.display, "keydown", "Alt_L")
        time.sleep(0.08)
        xdo(self.cfg.display, "key", ch)
        time.sleep(0.08)
        xdo(self.cfg.display, "keyup", "Alt_L")

    def snapshot(self, name: str, expect_change: bool = False) -> Path:
        stem = name[:-4] if name.endswith(".png") else name
        out_png = self.shots_dir / f"{stem}.png"
        captured = False
        if self.wid and shutil.which("import"):
            env = os.environ.copy()
            env["DISPLAY"] = self.cfg.display
            # ImageMagick `import` grabs the X server while it captures. One hung for ~20 min on
            # the shared Xvfb :45 while another emulator session was closing (CST run
            # 20261130_184951), freezing every X client; never wait on it unbounded.
            try:
                res = subprocess.run(
                    ["import", "-window", self.wid, str(out_png)],
                    env=env,
                    capture_output=True,
                    timeout=30,
                )
                captured = res.returncode == 0 and out_png.exists()
            except subprocess.TimeoutExpired:
                captured = False

        if not captured:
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
            if not self.bmp_path.exists():
                raise RuntimeError(f"DingusPPC did not write {self.bmp_path} for snapshot {name}")
            from PIL import Image

            Image.open(self.bmp_path).convert("RGB").save(out_png)
        archive_screenshot(out_png, run_id=self.run_dir.name, machine=self.cfg.machine,
                           meta={"cpu": self.cfg.cpu, "ram_mb": self.cfg.ram_mb})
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
        if self.finder_menu_ref is None:     # the first picture of a run is its boot desktop (the Finder's)
            self.finder_menu_ref = out_png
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
        return classify_llnub_events(self.events[since_idx:], self.fb_faults[fb_since_idx:],
                                     self.cfg.count_known_benign_asserts)

    def save_report(self, extra: dict[str, Any] | None = None) -> Path:
        verdict, faults = self.verdict()
        payload = {
            "run_name": self.cfg.run_name,
            "machine": self.cfg.machine,
            "ram_mb": self.cfg.ram_mb,
            "cpu": self.cfg.cpu,
            "golden_img": str(self.cfg.golden_img),
            "provenance": self.provenance,
            "native_g3_root": self.native_g3_root,
            "verdict": verdict,
            "fault_count": len(faults),
            "faults": faults,
            "events": self.events,
            # events with "compact": true have no decoded_044d; their raw_hex holds the whole frame
            "events_stored_compactly": sum(1 for e in self.events if e.get("compact")),
            "snapshots": self.snapshots,
            "fb_faults": self.fb_faults,
        }
        if extra:
            payload.update(extra)
        out = self.run_dir / "result.json"
        with out.open("w", encoding="utf-8") as fh:
            json.dump(payload, fh, indent=2)   # streamed: the whole text is not built in memory
        return out

    def close(self) -> None:
        seek_grab = self.run_dir / "_seek_grab.png"   # final closed-loop seek frame of the run
        if seek_grab.exists():
            archive_screenshot(seek_grab, run_id=self.run_dir.name, machine=self.cfg.machine,
                               meta={"cpu": self.cfg.cpu, "ram_mb": self.cfg.ram_mb})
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
        if self.xproc is not None:
            try:
                self.xproc.terminate()
                self.xproc.wait(timeout=3)
            except Exception:
                try:
                    self.xproc.kill()
                except Exception:
                    pass
            self.xproc = None
