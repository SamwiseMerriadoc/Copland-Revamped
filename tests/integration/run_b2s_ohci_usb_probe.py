#!/usr/bin/env python3
"""
run_b2s_ohci_usb_probe.py — Live DingusPPC PCI OHCI USB 1.1 + host-backed USB-MSC
read/write persistence probe on Beige Power Mac G3 (pmg3dt, Open Firmware 2.0f1)
with --pci_A1=OhciUsb --usb_msc_img=<host_img>.
"""
import os
import re
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
ROOT = REPO_ROOT.parent
ROM = (
    REPO_ROOT / "assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"
    if (REPO_ROOT / "assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM").exists()
    else ROOT / "artifacts/copland_emu/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"
)
WORK = REPO_ROOT / "build/b2s_ohci_probe"
DINGUS = (
    REPO_ROOT / "third_party/dingusppc/build/bin/dingusppc"
    if (REPO_ROOT / "third_party/dingusppc/build/bin/dingusppc").exists()
    else ROOT / "artifacts/copland_emu/dingusppc/build/bin/dingusppc"
)


def build_host_hfs_usb_image(img_path: Path, total_sectors: int = 128) -> None:
    buf = bytearray(total_sectors * 512)
    # LBA 0: Apple Driver Descriptor Map ("ER")
    struct.pack_into(">HHI", buf, 0 * 512, 0x4552, 512, total_sectors)
    # LBA 1: Apple Partition Map ("PM")
    struct.pack_into(">HxxIII", buf, 1 * 512, 0x504D, 1, 2, total_sectors - 2)
    buf[1 * 512 + 16 : 1 * 512 + 32] = b"Copland_USB_Host"
    buf[1 * 512 + 48 : 1 * 512 + 57] = b"Apple_HFS"
    # LBA 4: HFS Master Directory Block ("BD") at partition LBA 2 + 2
    struct.pack_into(">H", buf, 4 * 512 + 0, 0x4244)
    struct.pack_into(">H", buf, 4 * 512 + 18, 120)
    struct.pack_into(">I", buf, 4 * 512 + 20, 512)
    struct.pack_into(">H", buf, 4 * 512 + 34, 118)
    vol = b"HostUSB64K"
    buf[4 * 512 + 36] = len(vol)
    buf[4 * 512 + 37 : 4 * 512 + 37 + len(vol)] = vol
    # LBA 10: Initial host-written payload
    payload = b"HOST-IMG-INITIAL-PAYLOAD"
    buf[10 * 512 : 10 * 512 + len(payload)] = payload
    img_path.write_bytes(buf)


def read_until_ok(sock: socket.socket, timeout: float = 5.0) -> str:
    buf = b""
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf += chunk
            if b"0 >" in buf:
                break
        except socket.timeout:
            pass
    text = re.sub(rb"\x1b\[[0-9;]*[A-Za-z@]", b"", buf).decode(errors="replace")
    return text.replace("\r", "")


def run_cmd(sock: socket.socket, cmd: str, timeout: float = 3.0) -> str:
    sock.sendall((cmd + "\r").encode("ascii"))
    return read_until_ok(sock, timeout)


def main() -> int:
    for p in (ROM, DINGUS):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    WORK.mkdir(parents=True, exist_ok=True)
    usb_img = WORK / "test_usb_msc_64k.img"
    build_host_hfs_usb_image(usb_img, total_sectors=128)

    sock_path = WORK / "dingussocket"
    if sock_path.exists():
        sock_path.unlink()

    env = os.environ.copy()
    env.setdefault("SDL_AUDIODRIVER", "dummy")
    if "DISPLAY" not in env:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        from copland_a2_harness import ensure_xvfb

        ensure_xvfb(":47")
        env["DISPLAY"] = ":47"

    proc = subprocess.Popen(
        [
            str(DINGUS), "-m", "pmg3dt", "-b", str(ROM), "-w", str(WORK),
            "--pci_A1=OhciUsb",
            f"--usb_msc_img={usb_img}",
            "--serial_backend", "socket", "--rambank1_size", "64",
            "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
            "--setenv", "output-device=ttya", "-r",
        ],
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )

    for _ in range(40):
        if sock_path.exists():
            break
        time.sleep(0.1)

    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(1.0)
    sock.connect(str(sock_path))

    read_until_ok(sock, 6.0)

    transcript = []
    for c in ["hex", "dev /pci ls", "dev /pci/pci1045,c861 .properties"]:
        out = run_cmd(sock, c, 3.0)
        transcript.append(f"> {c}\n{out.strip()}")

    props_text = transcript[-1]
    m_bar = re.search(r"assigned-addresses\s+([0-9A-Fa-f]{8})\s+00000000\s+([0-9A-Fa-f]{8})", props_text)
    phys_hi = m_bar.group(1).lower() if m_bar else "82006810"
    bar0 = m_bar.group(2).lower() if m_bar else "81800000"

    mmio_cmds = [
        f'{bar0} 0 {phys_hi} 1000 " map-in" " /pci" open-dev $call-method value ohci-bar',
        "ohci-bar 0 + rl@ .",          # HcRevision == 10
        "ohci-bar 48 + rl@ .",         # HcRhDescriptorA == 1000002
        "ohci-bar 54 + rl@ .",         # HcRhPortStatus[0] before reset == 10101
        "10 ohci-bar 54 + rl!",        # Trigger Port 1 Reset (PRS)
        "ohci-bar 54 + rl@ .",         # HcRhPortStatus[0] after reset == 110103
        "ohci-bar 104 + rl@ .",        # MSC_REG_SECTORS == 80 (128 sectors)
        "ohci-bar 108 + rl@ .",        # MSC_REG_STATUS == 3 (ready + host-backed)
        "0 ohci-bar 100 + rl!",        # LBA 0 ("ER")
        "ohci-bar 200 + l@ .",
        "1 ohci-bar 100 + rl!",        # LBA 1 ("PM" + "Apple_HFS")
        "ohci-bar 200 + l@ .",
        "ohci-bar 230 + 9 type cr",
        "4 ohci-bar 100 + rl!",        # LBA 4 ("BD" + "HostUSB64K")
        "ohci-bar 200 + l@ .",
        "ohci-bar 225 + a type cr",
        "a ohci-bar 100 + rl!",        # LBA 10 (initial host payload)
        "ohci-bar 200 + 18 type cr",
        "c ohci-bar 100 + rl!",        # LBA 12: live PowerPC guest write-through
        "434F504C ohci-bar 200 + l!",  # "COPL"
        "55534221 ohci-bar 204 + l!",  # "USB!"
    ]

    for c in mmio_cmds:
        out = run_cmd(sock, c, 3.0)
        transcript.append(f"> {c}\n{out.strip()}")

    sock.close()
    proc.terminate()
    try:
        proc.communicate(timeout=3)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.communicate(timeout=3)

    full_out = "\n".join(transcript)
    persisted = usb_img.read_bytes()[12 * 512 : 12 * 512 + 8]

    checks = {
        "pci_enumerated": "pci1045,c861" in full_out and "device_type             usb" in full_out,
        "bar0_assigned": m_bar is not None,
        "hc_revision_0x10": "ohci-bar 0 + rl@ . 10  ok" in full_out,
        "rh_desc_a_2ports": "1000002  ok" in full_out,
        "port1_connected": "10101  ok" in full_out,
        "port1_reset_enabled": "110103  ok" in full_out,
        "host_img_128_sectors": "ohci-bar 104 + rl@ . 80  ok" in full_out,
        "host_img_status_backed": "ohci-bar 108 + rl@ . 3  ok" in full_out,
        "msc_lba0_ER": "45520200  ok" in full_out,
        "msc_lba1_Apple_HFS": "504D0000  ok" in full_out and "Apple_HFS" in full_out,
        "msc_lba4_HostUSB64K": "42440000  ok" in full_out and "HostUSB64K" in full_out,
        "msc_lba10_host_payload": "HOST-IMG-INITIAL-PAYLOAD" in full_out,
        "guest_write_persisted_to_host_img": persisted == b"COPLUSB!",
    }
    print(f"[OHCI HOST-IMG LIVE PROBE] (pmg3dt, pci_A1=OhciUsb, BAR0=0x{bar0}, img={usb_img.name})")
    all_ok = True
    for k, v in checks.items():
        print(f"  {k}: {'PASS' if v else 'FAIL'}")
        all_ok = all_ok and v
    print(f"  host_img_lba12_bytes: {persisted!r}")

    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
