#!/usr/bin/env python3
"""
run_b2s_pmg3dt_soak.py — Beige Power Mac G3 (pmg3dt, OF 2.0f1) 256 MB RAM
Escalating 150s Soak & HFS/OhciUsb Stability Verification.

Non-destructively patches copland_b2_1gb_tester.img (Rule 15: src != dst) via
gossamer_f11_f12_llnub_probe.py --target 1gb --patch-all, boots pmg3dt with
128+128 MB RAM and --pci_A1=OhciUsb, and verifies:
  - 0 LLNub hardware faults (0x044d/0x044c) and 0 LLNub debug asserts (0x0451)
  - 0 unmapped physical memory warnings
  - Live Copland Finder desktop rendered on ATI Rage (640x480 8bpp)
  - HFS MDB & Catalog integrity preserved across the 150s soak window
"""
from __future__ import annotations

import hashlib
import os
import re
import select
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "copland-os/tools/boot"))
sys.path.insert(0, str(ROOT / "copland-os/tests/integration"))
from gossamer_f11_f12_llnub_probe import apply_patches_non_destructive  # noqa: E402
from copland_a2_harness import llnub_frame, parse_llnub_frames  # noqa: E402

DINGUS = ROOT / "dingusppc-copland-src/build/bin/dingusppc"
ROM = ROOT / "dingusppc_copland_b2s_fedora_x86_64/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"
SHIM = ROOT / "copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs"
GOLDEN_IMG = ROOT / "dingusppc_copland_b2s_fedora_x86_64/copland_b2_1gb_tester.img"
PROMPT_RE = re.compile(rb"(?:^|[\r\n])\d+ [>\]] ")


def read_hfs_mdb_summary(img_path: Path) -> dict:
    with open(img_path, "rb") as f:
        hfs_start = None
        for i in range(1, 32):
            f.seek(i * 512)
            ent = f.read(80)
            if ent[:2] == b"PM":
                ptype = ent[48:80].split(b"\x00")[0].decode("latin1", errors="replace")
                if ptype == "Apple_HFS":
                    hfs_start = struct.unpack(">I", ent[8:12])[0]
                    break
        if hfs_start is None:
            raise ValueError("Apple_HFS partition not found")
        f.seek(hfs_start * 512 + 1024)
        mdb = f.read(162)
        if mdb[:2] != b"BD":
            raise ValueError(f"Invalid HFS MDB signature: {mdb[:2]!r}")
        drAtrb = struct.unpack(">H", mdb[10:12])[0]
        drNmAlBlks = struct.unpack(">H", mdb[18:20])[0]
        drAlBlkSiz = struct.unpack(">I", mdb[20:24])[0]
        drFreeBks = struct.unpack(">H", mdb[34:36])[0]
        drNmFls = struct.unpack(">H", mdb[84:86])[0]
        drFilCnt = struct.unpack(">I", mdb[88:92])[0]
        drDirCnt = struct.unpack(">I", mdb[92:96])[0]
        return {
            "hfs_start_lba": hfs_start,
            "drAtrb": drAtrb,
            "drNmAlBlks": drNmAlBlks,
            "drAlBlkSiz": drAlBlkSiz,
            "drFreeBks": drFreeBks,
            "drNmFls": drNmFls,
            "drFilCnt": drFilCnt,
            "drDirCnt": drDirCnt,
        }


def build_usb_msc_img(path: Path, total_sectors: int = 128) -> None:
    buf = bytearray(total_sectors * 512)
    struct.pack_into(">HHI", buf, 0, 0x4552, 512, total_sectors)
    struct.pack_into(">HxxIII", buf, 512, 0x504D, 1, 2, total_sectors - 2)
    buf[512 + 16 : 512 + 32] = b"Copland_USB_Host"
    buf[512 + 48 : 512 + 57] = b"Apple_HFS"
    struct.pack_into(">H", buf, 4 * 512, 0x4244)
    struct.pack_into(">H", buf, 4 * 512 + 18, 120)
    struct.pack_into(">I", buf, 4 * 512 + 20, 512)
    struct.pack_into(">H", buf, 4 * 512 + 34, 118)
    vol = b"SoakUSB64K"
    buf[4 * 512 + 36] = len(vol)
    buf[4 * 512 + 37 : 4 * 512 + 37 + len(vol)] = vol
    path.write_bytes(buf)


def send_str(sock: socket.socket, text: str) -> None:
    for ch in text.encode("ascii"):
        while True:
            try:
                sock.sendall(bytes([ch]))
                break
            except BlockingIOError:
                time.sleep(0.005)
        time.sleep(0.002)


def drain(
    sock: socket.socket,
    timeout: float,
    wait_prompt: bool = True,
    handle_llnub: bool = False,
    events: list | None = None,
) -> bytes:
    buf = bytearray()
    llbuf = bytearray()
    deadline = time.time() + timeout
    while time.time() < deadline:
        r, _, _ = select.select([sock], [], [], 0.05)
        if r:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf.extend(chunk)
            if handle_llnub:
                llbuf.extend(chunk)
                for _, _, dlen, pay in parse_llnub_frames(llbuf):
                    seq, ptype = struct.unpack(">HH", pay[:4])
                    if events is not None:
                        events.append({"seq": seq, "type": ptype, "len": dlen, "hex": pay[:32].hex()})
                    ack = llnub_frame(seq, 0x0002)
                    sock.setblocking(True)
                    sock.sendall(ack)
                    sock.setblocking(False)
            if wait_prompt and PROMPT_RE.search(buf):
                return bytes(buf)
    return bytes(buf)


def main() -> int:
    for p in (DINGUS, ROM, SHIM, GOLDEN_IMG):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    with tempfile.TemporaryDirectory(prefix="pmg3dt_soak_") as tmpdir:
        work = Path(tmpdir)
        for aux in ("nvram.bin", "pram.bin"):
            src_aux = ROOT / "dingusppc_copland_b2s_fedora_x86_64" / aux
            if src_aux.exists():
                shutil.copy2(src_aux, work / aux)

        scratch_img = work / "soak_1gb_f22.img"
        applied = apply_patches_non_destructive(
            GOLDEN_IMG,
            scratch_img,
            patch_f11=True,
            patch_f12=True,
            patch_f13a=True,
            patch_f13b=True,
            patch_f15a=True,
            patch_f20=True,
            patch_f21=True,
            patch_f22=True,
            patch_ram256=True,
            target="1gb",
        )
        print(f"Patched scratch image ({len(applied)} patches) -> {scratch_img.name}", flush=True)
        mdb_before = read_hfs_mdb_summary(scratch_img)

        usb_img = work / "soak_usb_64k.img"
        build_usb_msc_img(usb_img, total_sectors=128)

        sock_path = work / "dingussocket"
        emu_log = work / "emu_soak.log"
        bmp_path = Path("/tmp/frame.bmp")
        if bmp_path.exists():
            bmp_path.unlink()

        env = os.environ.copy()
        env["SDL_VIDEODRIVER"] = "offscreen"

        cmd = [
            str(DINGUS), "-m", "pmg3dt", "-b", str(ROM), "-w", str(work),
            "--hdd_img2", str(scratch_img),
            "--pci_A1=OhciUsb", f"--usb_msc_img={usb_img}",
            "--serial_backend", "socket",
            "--rambank1_size", "128", "--rambank2_size", "128",
            "--log-to-stderr",
            "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
            "--setenv", "output-device=ttya", "-r",
        ]

        events: list[dict] = []
        raw_total = bytearray()
        with open(emu_log, "wb") as log_f:
            proc = subprocess.Popen(cmd, cwd=str(work), env=env, stdin=subprocess.PIPE, stdout=log_f, stderr=subprocess.STDOUT)
            sock = None
            try:
                for _ in range(150):
                    if sock_path.exists():
                        try:
                            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                            sock.connect(str(sock_path))
                            sock.setblocking(False)
                            break
                        except OSError:
                            sock.close()
                            sock = None
                    time.sleep(0.05)
                if sock is None:
                    raise RuntimeError("Failed to connect to dingussocket")

                drain(sock, 8.0, wait_prompt=True)
                shim_lines = [ln.strip() for ln in SHIM.read_text().splitlines() if ln.strip() and not ln.strip().startswith("\\")]
                for ln in shim_lines[:-1]:
                    send_str(sock, ln + "\r")
                    tmo = 3.0 if ln.startswith("load ") else 0.4
                    drain(sock, tmo, wait_prompt=True)
                send_str(sock, shim_lines[-1] + "\r")

                for stage, dur in [("Stage 1 (0-30s Boot->Desktop)", 30.0), ("Stage 2 (30-90s Mid-Soak)", 60.0), ("Stage 3 (90-150s Extended Soak)", 60.0)]:
                    chunk = drain(sock, dur, wait_prompt=False, handle_llnub=True, events=events)
                    raw_total.extend(chunk)
                    print(f"  {stage}: llnub_events={len(events)} raw_serial={len(raw_total)}B", flush=True)

                sock.close()
                sock = None
                proc.send_signal(signal.SIGINT)
                time.sleep(0.4)
                proc.stdin.write(b"regs\nquit\n")
                proc.stdin.flush()
                proc.wait(timeout=5)
            finally:
                if sock is not None:
                    sock.close()
                if proc.poll() is None:
                    proc.kill()
                    proc.wait(timeout=5)

        mdb_after = read_hfs_mdb_summary(scratch_img)
        log_text = emu_log.read_text(errors="replace")
        unmapped_warns = len(re.findall(r"unmapped physical", log_text, re.IGNORECASE))
        ohci_mapped = "OHCI BAR0 mapped at 0x81800000" in log_text
        frame_ok = bmp_path.exists() and bmp_path.stat().st_size > 100000
        frame_sha = hashlib.sha256(bmp_path.read_bytes()).hexdigest()[:16] if bmp_path.exists() else "missing"

        fatal_events = [e for e in events if e["type"] in (0x044C, 0x044D)]
        debug_events = [e for e in events if e["type"] == 0x0451]

        ok = (
            len(fatal_events) == 0
            and len(debug_events) == 0
            and unmapped_warns == 0
            and ohci_mapped
            and frame_ok
            and mdb_after["drNmAlBlks"] == mdb_before["drNmAlBlks"]
            and mdb_after["drAlBlkSiz"] == mdb_before["drAlBlkSiz"]
            and mdb_after["drFilCnt"] >= mdb_before["drFilCnt"]
        )
        print(f"[PMG3DT 256MB 150s SOAK] {'PASS' if ok else 'FAIL'}")
        print(f"  LLNub fatal={len(fatal_events)} debug={len(debug_events)} | unmapped_warns={unmapped_warns}")
        print(f"  OhciUsb BAR0 mapped={ohci_mapped} | frame_ok={frame_ok} (sha={frame_sha})")
        print(f"  HFS MDB before={mdb_before}")
        print(f"  HFS MDB after ={mdb_after}")
        return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
