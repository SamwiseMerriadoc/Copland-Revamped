#!/usr/bin/env python3
"""
run_b2s_ndrv_autoload.py — Live Copland D11E4 boot on pmg3dt (256 MB RAM) with
B2S_Drivers.pef (TheDriverDescription + DoDriverIO + B2S_NdrvInit) attached as
'driver,AAPL,MacOS,PowerPC' on /pci/pci1045,c861 (OhciUsb).
"""
import os
import re
import select
import shutil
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
PEF_PATH = ROOT / "copland-os/build/pef/B2S_Drivers.pef"
PROMPT_RE = re.compile(rb"(?:^|[\r\n])\d+ [>\]] ")


def send_str(sock: socket.socket, text: str) -> None:
    raw = text.encode("ascii")
    for j in range(0, len(raw), 4):
        sock.sendall(raw[j : j + 4])
        time.sleep(0.001)


def drain(sock: socket.socket, timeout: float, wait_prompt: bool = True, handle_llnub: bool = False):
    buf = bytearray()
    llbuf = bytearray()
    events = []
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
                for _, _, _, pay in parse_llnub_frames(llbuf):
                    seq, ptype = struct.unpack(">HH", pay[:4])
                    events.append((seq, ptype))
                    sock.setblocking(True)
                    sock.sendall(llnub_frame(seq, 0x0002))
                    sock.setblocking(False)
            if wait_prompt and PROMPT_RE.search(buf):
                return bytes(buf), events
    return bytes(buf), events


def run_cmd(sock: socket.socket, cmd: str, timeout: float = 5.0) -> str:
    send_str(sock, cmd + "\r")
    b, _ = drain(sock, timeout, wait_prompt=True)
    return b.decode(errors="replace")


def main() -> int:
    for p in (DINGUS, ROM, SHIM, GOLDEN_IMG, PEF_PATH):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    pef_bytes = PEF_PATH.read_bytes()
    with tempfile.TemporaryDirectory(prefix="b2s_ndrv_") as tmpdir:
        work = Path(tmpdir)
        for aux in ("nvram.bin", "pram.bin"):
            src_aux = ROOT / "dingusppc_copland_b2s_fedora_x86_64" / aux
            if src_aux.exists():
                shutil.copy2(src_aux, work / aux)

        scratch = work / "ndrv_1gb_f22.img"
        apply_patches_non_destructive(
            GOLDEN_IMG,
            scratch,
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
        usb_img = work / "ndrv_usb_64k.img"
        usb_img.write_bytes(b"\x00" * (128 * 512))

        sock_path = work / "dingussocket"
        bmp_path = Path("/tmp/frame.bmp")
        if bmp_path.exists():
            bmp_path.unlink()
        env = os.environ.copy()
        env["SDL_VIDEODRIVER"] = "offscreen"

        proc = subprocess.Popen(
            [
                str(DINGUS), "-m", "pmg3dt", "-b", str(ROM), "-w", str(work),
                "--hdd_img2", str(scratch),
                "--pci_A1=OhciUsb", f"--usb_msc_img={usb_img}",
                "--serial_backend", "socket", "--rambank1_size", "128", "--rambank2_size", "128",
                "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
                "--setenv", "output-device=ttya", "-r",
            ],
            cwd=str(work),
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        s = None
        try:
            for _ in range(150):
                if sock_path.exists():
                    try:
                        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                        s.connect(str(sock_path))
                        s.setblocking(False)
                        break
                    except OSError:
                        s.close()
                        s = None
                time.sleep(0.05)
            if s is None:
                raise RuntimeError("Failed to connect to dingussocket")

            drain(s, 8.0, wait_prompt=True)
            run_cmd(s, "hex")
            run_cmd(s, '" /chosen" find-package drop " mmu" rot get-package-property drop decode-int nip nip constant mmu-ih')
            run_cmd(s, '600000 10000 0 " claim" mmu-ih $call-method drop')
            run_cmd(s, '600000 600000 10000 0 " map" mmu-ih $call-method')
            run_cmd(s, ": w ( addr val -- addr+4 ) over l! 4 + ;")

            padded = pef_bytes + b"\x00" * ((4 - len(pef_bytes) % 4) % 4)
            words = [struct.unpack(">I", padded[i : i + 4])[0] for i in range(0, len(padded), 4)]
            for i in range(0, len(words), 8):
                chunk = words[i : i + 8]
                out = run_cmd(s, f"{0x600000 + i * 4:x} " + " ".join(f"{w:x} w" for w in chunk) + " drop")
                if "ok" not in out:
                    raise RuntimeError(f"upload failed at {0x600000 + i * 4:#x}")

            run_cmd(s, "dev /pci/pci1045,c861")
            out_prop = run_cmd(s, f'600000 {len(pef_bytes):x} encode-bytes " driver,AAPL,MacOS,PowerPC" property')
            run_cmd(s, "device-end")
            if "ok" not in out_prop:
                raise RuntimeError("Failed to attach driver,AAPL,MacOS,PowerPC property")

            shim_lines = [ln.strip() for ln in SHIM.read_text().splitlines() if ln.strip() and not ln.strip().startswith("\\")]
            for ln in shim_lines[:-1]:
                send_str(s, ln + "\r")
                drain(s, 3.0 if ln.startswith("load ") else 0.4, wait_prompt=True)
            send_str(s, shim_lines[-1] + "\r")

            _, events = drain(s, 25.0, wait_prompt=False, handle_llnub=True)
            frame_ok = bmp_path.exists() and bmp_path.stat().st_size > 100000
            ok = len(events) == 0 and frame_ok
            print(f"[B2S_Drivers NDRV AUTO-LOAD] pmg3dt 256MB: {'PASS' if ok else 'FAIL'} (llnub={len(events)}, frame_ok={frame_ok})")
            return 0 if ok else 1
        finally:
            if s is not None:
                s.close()
            proc.kill()
            proc.wait(timeout=5)


if __name__ == "__main__":
    raise SystemExit(main())
