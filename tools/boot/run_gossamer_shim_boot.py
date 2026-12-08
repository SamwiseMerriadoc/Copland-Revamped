#!/usr/bin/env python3
"""
run_gossamer_shim_boot.py — Boots Copland D11E4 Beta B2 FINAL (winref_fix.img)
on Beige Power Mac G3 (pmg3dt, OF 2.0f1) using gossamer_of20f1_boot_shim.fs.
"""
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SHIM = Path(__file__).resolve().parent / "gossamer_of20f1_boot_shim.fs"
ROM = ROOT / "artifacts/copland_emu/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"
HDD = ROOT / "artifacts/copland_emu/b2_outer_banks/copland_b2_outer_banks_winref_fix.img"
WORK = ROOT / "artifacts/copland_emu/b2_outer_banks/gossamer_work"
DINGUS = ROOT / "artifacts/copland_emu/dingusppc/build/bin/dingusppc"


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
    return re.sub(rb"\x1b\[[0-9;]*[A-Za-z@]", b"", buf).decode(errors="replace")


def main() -> int:
    for p in (SHIM, ROM, HDD, DINGUS):
        if not p.exists():
            print(f"Missing required file: {p}", file=sys.stderr)
            return 1

    sock_path = WORK / "dingussocket"
    if sock_path.exists():
        sock_path.unlink()

    proc = subprocess.Popen(
        [
            str(DINGUS), "-m", "pmg3dt", "-b", str(ROM), "-w", str(WORK),
            "--hdd_img2", str(HDD), "--serial_backend", "socket", "--rambank1_size", "64",
            "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya",
            "--setenv", "output-device=ttya", "-r",
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        env={**os.environ, "COPLAND_PC_SAMPLE": "1"},  # [PC] samples are opt-in in the patched DingusPPC
    )

    for _ in range(30):
        if sock_path.exists():
            break
        time.sleep(0.1)

    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(1.0)
    sock.connect(str(sock_path))

    read_until_ok(sock, 6.0)
    lines = [
        ln.strip()
        for ln in SHIM.read_text(encoding="utf-8").splitlines()
        if ln.strip() and not ln.strip().startswith("\\")
    ]
    output_log = []
    for ln in lines:
        sock.sendall((ln + "\r").encode("ascii"))
        wait_t = 15.0 if ln.startswith("boot ") else 3.0
        output_log.append(f"> {ln}\n{read_until_ok(sock, wait_t)}")

    sock.close()
    proc.terminate()
    _, err = proc.communicate(timeout=3)
    print("\n".join(output_log))
    errs = err.decode(errors="replace").splitlines()
    pcs = [l for l in errs if "[PC]" in l]
    print(f"\n[SUMMARY] SCSI_CDBs={sum(1 for l in errs if 'SCSI_CDB' in l)}, PC_samples={len(pcs)}")
    for l in pcs[-8:]:
        print(" ", l)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
