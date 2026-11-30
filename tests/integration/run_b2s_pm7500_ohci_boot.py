#!/usr/bin/env python3
"""
run_b2s_pm7500_ohci_boot.py — Live Copland D11E4 (pm7500, OF 1.0.5) boot test
with DingusPPC PCI OHCI USB controller (--pci_A1=OhciUsb) and host-backed
64 KiB HFS USB-MSC image (--usb_msc_img=...).
"""
import os
import select
import shutil
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
ROOT = REPO_ROOT.parent
sys.path.insert(0, str(REPO_ROOT / "tests/integration"))
from copland_a2_harness import (
    P2_FORTH_LINES,
    ensure_xvfb,
    llnub_frame,
    parse_llnub_frames,
    save_frame_png,
)
sys.path.insert(0, str(REPO_ROOT / "tests/regression"))
from run_a3_stress import count_hfs_catalog_records


def build_host_hfs_usb_image(img_path: Path, total_sectors: int = 128) -> None:
    buf = bytearray(total_sectors * 512)
    struct.pack_into(">HHI", buf, 0 * 512, 0x4552, 512, total_sectors)
    struct.pack_into(">HxxIII", buf, 1 * 512, 0x504D, 1, 2, total_sectors - 2)
    buf[1 * 512 + 16 : 1 * 512 + 32] = b"Copland_USB_7500"
    buf[1 * 512 + 48 : 1 * 512 + 57] = b"Apple_HFS"
    struct.pack_into(">H", buf, 4 * 512 + 0, 0x4244)
    struct.pack_into(">H", buf, 4 * 512 + 18, 120)
    struct.pack_into(">I", buf, 4 * 512 + 20, 512)
    struct.pack_into(">H", buf, 4 * 512 + 34, 118)
    vol = b"PM7500USB"
    buf[4 * 512 + 36] = len(vol)
    buf[4 * 512 + 37 : 4 * 512 + 37 + len(vol)] = vol
    img_path.write_bytes(buf)


def main() -> int:
    workdir = REPO_ROOT / "build/b2s_pm7500_ohci"
    workdir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = REPO_ROOT / "tests/fixtures/ofpt"
    dingus = (
        REPO_ROOT / "third_party/dingusppc/build/bin/dingusppc"
        if (REPO_ROOT / "third_party/dingusppc/build/bin/dingusppc").exists()
        else ROOT / "artifacts/copland_emu/dingusppc/build/bin/dingusppc"
    )
    rom = REPO_ROOT / "assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM"
    img_src = (
        REPO_ROOT / "build/gossamer_live/copland_b2s_256mb_pm7500.img"
        if (REPO_ROOT / "build/gossamer_live/copland_b2s_256mb_pm7500.img").exists()
        else REPO_ROOT / "Copland_Master_Archive_Alpha_v3.0_to_Beta_v2.1_Complete/builds/disk_images/copland_b2_outer_banks.img"
    )

    for p in (dingus, rom, img_src, ofpt_dir / "ofpt_4177.txt"):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    scratch = workdir / "scratch_b2s_pm7500_ohci.img"
    usb_img = workdir / "test_pm7500_usb_64k.img"
    shutil.copyfile(img_src, scratch)
    build_host_hfs_usb_image(usb_img, total_sectors=128)
    cat_before = count_hfs_catalog_records(scratch)

    sock_path = workdir / "dingussocket"
    if sock_path.exists():
        sock_path.unlink()
    bmp_path = Path("/tmp/frame.bmp")
    if bmp_path.exists():
        bmp_path.unlink()

    ensure_xvfb(":44")
    env = os.environ.copy()
    env["DISPLAY"] = ":44"

    cmd = [
        str(dingus), "-m", "pm7500", "--cpu", "601", "-b", str(rom), "-w", str(workdir),
        "--hdd_img", str(scratch),
        "--pci_A1=OhciUsb", f"--usb_msc_img={usb_img}",
        "--serial_backend", "socket", "--rambank1_size", "64",
        "--mon_id", "HiRes12-14in", "--swap-command-option",
        "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
        "--setenv", "output-device=ttya", "-r",
    ]
    proc = subprocess.Popen(
        cmd, cwd=str(workdir), env=env,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
    )

    raw_rx = bytearray()
    llnub_buf = bytearray()
    llnub_faults = []
    pci_probe_text = ""
    shot_ok = False

    try:
        sock = None
        for _ in range(120):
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
            print("Failed to connect to DingusPPC serial socket", file=sys.stderr)
            return 1

        def send_bytes(data: bytes, delay: float = 0.003) -> None:
            sock.setblocking(True)
            sock.settimeout(5.0)
            for i in range(0, len(data), 8):
                sock.sendall(data[i : i + 8])
                if delay:
                    time.sleep(delay)
            sock.setblocking(False)

        def drain(sec: float = 0.25, stop_pat: bytes | None = None, handle_llnub: bool = False) -> bytes:
            buf = bytearray()
            t0 = time.time()
            while time.time() - t0 < sec:
                r, _, _ = select.select([sock], [], [], 0.05)
                if r:
                    chunk = sock.recv(4096)
                    if not chunk:
                        break
                    buf.extend(chunk)
                    raw_rx.extend(chunk)
                    if handle_llnub:
                        llnub_buf.extend(chunk)
                        for _, _, _, pay in parse_llnub_frames(llnub_buf):
                            seq, ptype = struct.unpack(">HH", pay[:4])
                            if ptype >= 0x03E8:
                                send_bytes(llnub_frame(seq, 0x0002), delay=0.0)
                            if ptype in (0x044D, 0x0451, 0x044C):
                                llnub_faults.append(f"0x{ptype:04x}")
                    if stop_pat and stop_pat in buf:
                        break
            return bytes(buf)

        pbuf = drain(12.0, b"0 > ")
        ofw_ok = b"0 > " in pbuf
        if ofw_ok:
            send_bytes(b"dev /bandit ls\r", 0.003)
            pci_probe_text += drain(1.0).decode("latin1", errors="replace")
            send_bytes(b"dev /bandit/pci1045,c861 .properties\r", 0.003)
            pci_probe_text += drain(1.0).decode("latin1", errors="replace")

            for ln in P2_FORTH_LINES:
                send_bytes((ln + "\r").encode("ascii"), 0.003)
                drain(0.20)
            for ln in (ofpt_dir / "ofpt_4177.txt").read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
                ln = ln.strip()
                if not ln or ln.startswith("\\"):
                    continue
                send_bytes((ln + "\r").encode("ascii"), 0.002)
                drain(0.04)
            drain(0.20)
            send_bytes(b"setenv load-base 600000\r", 0.003)
            drain(0.25)
            send_bytes(b'" scsi/sd@0" try\r', 0.003)

        boot_t0 = time.time()
        while time.time() - boot_t0 < 44.0:
            drain(0.25, handle_llnub=True)
            if not shot_ok and (time.time() - boot_t0) >= 40.0:
                shot_path = workdir / "b2s_pm7500_ohci_40s.png"
                shot_path.parent.mkdir(parents=True, exist_ok=True)
                shot_ok = save_frame_png(shot_path, bmp_path)
        sock.close()
    finally:
        proc.terminate()
        try:
            _, err_bytes = proc.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()
            _, err_bytes = proc.communicate(timeout=3)
        cat_after = count_hfs_catalog_records(scratch)
        if scratch.exists():
            scratch.unlink()
        if usb_img.exists():
            usb_img.unlink()

    err_text = err_bytes.decode("latin1", errors="replace")
    log_path = workdir / "dingusppc.log"
    log_text = log_path.read_text(encoding="latin1", errors="replace") if log_path.exists() else ""
    checks = {
        "ofw_105_prompt": ofw_ok,
        "bandit_ohci_enumerated": "pci1045,c861" in pci_probe_text and "000C0310" in pci_probe_text.upper(),
        "host_usb_img_mounted": "Mounted host USB-MSC image" in err_text or "Mounted host USB-MSC image" in log_text,
        "copland_boot_zero_llnub_faults": len(llnub_faults) == 0,
        "copland_hfs_catalog_intact": cat_after["total"] >= cat_before["total"],
        "copland_40s_framebuffer_captured": shot_ok,
    }
    print(f"[PM7500 + OHCI LIVE COPLAND BOOT] serial={len(raw_rx)} B, cat={cat_before['total']}->{cat_after['total']}, faults={len(llnub_faults)}")
    all_ok = True
    for k, v in checks.items():
        print(f"  {k}: {'PASS' if v else 'FAIL'}")
        all_ok = all_ok and v
    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
