#!/usr/bin/env python3
"""
run_b2_gossamer_boot_test.py — Beta Milestone B2 ("Outer Banks")
Live Open Firmware 2.0f1 + Copland D11E4 boot test on Beige Power Mac G3 (Gossamer / pmg3dt)
4 MB Old World ROM (79D68D63) with Copland B2 image attached on MeshHeathrow SCSI (--hdd_img2).
"""
import json, os, select, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path("artifacts/copland_emu/a2_harness").resolve()))
from copland_a2_harness import (
    llnub_frame, parse_llnub_frames, ensure_xvfb, save_frame_png, snapshot_mdb
)
sys.path.insert(0, str(Path("artifacts/copland_emu/a3_stress").resolve()))
from run_a3_stress import count_hfs_catalog_records


def run_gossamer_ofw_copland_test(rom_path: Path, label: str, ram_mb: int = 64, boot_window: float = 40.0):
    workdir = Path("artifacts/copland_emu/b2_outer_banks/gossamer_work").resolve()
    workdir.mkdir(parents=True, exist_ok=True)
    out_dir = Path("artifacts/copland_emu/b2_outer_banks/gossamer_runs").resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = Path("artifacts/copland_emu/a2_harness/ofpt").resolve()

    # Copy valid OF NVRAM partition so --setenv auto-boot?=false & ttya work on Gossamer
    nvram_src = Path("artifacts/copland_emu/a2_harness/fixtures/nvram.bin").resolve()
    shutil.copyfile(nvram_src, workdir / "nvram.bin")

    dingus = Path("artifacts/copland_emu/dingusppc/build/bin/dingusppc").resolve()
    img_src = Path("artifacts/copland_emu/b2_outer_banks/copland_b2_outer_banks_list_fsobj_fix.img").resolve()
    scratch = workdir / f"scratch_{label}.img"
    shutil.copyfile(img_src, scratch)
    cat_before = count_hfs_catalog_records(scratch)
    mdb_before = snapshot_mdb(scratch)

    sock_path = workdir / "dingussocket"
    if sock_path.exists():
        sock_path.unlink()
    bmp_path = Path("/tmp/frame.bmp")
    if bmp_path.exists():
        bmp_path.unlink()

    ensure_xvfb(":44")
    env = os.environ.copy()
    env["DISPLAY"] = ":44"

    dlog_path = out_dir / f"{label}_dingusppc.log"
    cmd = [
        str(dingus), "-m", "pmg3dt",
        "-b", str(rom_path),
        "-w", str(workdir),
        "--hdd_img2", str(scratch),
        "--serial_backend", "socket",
        "--rambank1_size", str(ram_mb),
        "--log-to-stderr",
        "--setenv", "auto-boot?=false",
        "--setenv", "input-device=ttya",
        "--setenv", "output-device=ttya",
        "-r",
    ]
    print(f"[{label}] Launching pmg3dt with MeshHeathrow SCSI (--hdd_img2)...")
    log_f = open(dlog_path, "wb")
    proc = subprocess.Popen(cmd, cwd=str(workdir), env=env, stdin=subprocess.DEVNULL, stdout=log_f, stderr=log_f)

    raw_rx = bytearray()
    llnub_buf = bytearray()
    llnub_events = []
    shots = []
    ofw_probe = ""
    boot_out = ""
    boot_t0 = time.time()
    host_seq = 2

    try:
        s = None
        for _ in range(120):
            if sock_path.exists():
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.connect(str(sock_path))
                    s.setblocking(False)
                    break
                except OSError:
                    s.close()
                    s = None
            if proc.poll() is not None:
                break
            time.sleep(0.05)

        def send_str(text: str, delay: float = 0.003):
            if s is None:
                return
            data = text.encode("ascii", errors="ignore")
            s.setblocking(True)
            s.settimeout(5.0)
            for i in range(0, len(data), 8):
                s.sendall(data[i:i+8])
                if delay:
                    time.sleep(delay)
            s.setblocking(False)

        def drain(sec: float = 0.4, stop_pat: bytes | None = None, handle_llnub: bool = False):
            nonlocal host_seq
            buf = bytearray()
            t0 = time.time()
            while time.time() - t0 < sec:
                if proc.poll() is not None:
                    break
                if s is not None:
                    r, _, _ = select.select([s], [], [], 0.05)
                    if r:
                        c = s.recv(4096)
                        if not c:
                            break
                        buf.extend(c)
                        raw_rx.extend(c)
                        if handle_llnub:
                            llnub_buf.extend(c)
                            for hck, dck, dlen, pay in parse_llnub_frames(llnub_buf):
                                seq, ptype = struct.unpack(">HH", pay[:4])
                                t_rel = round(time.time() - boot_t0, 2)
                                msg = ""
                                if ptype == 0x0451:
                                    msg = pay[6:].split(b"\x00", 1)[0].decode("mac_roman", errors="replace")
                                llnub_events.append({
                                    "t": t_rel, "seq": seq, "ptype": f"0x{ptype:04x}",
                                    "len": dlen, "msg": msg, "hex": pay[:24].hex()
                                })
                                if ptype in (0x044d, 0x044e, 0x0451):
                                    # Send resume ack if needed
                                    pass
                        if stop_pat and stop_pat in buf:
                            break
                else:
                    time.sleep(0.05)
            return bytes(buf)

        # Wait for Open Firmware 2.0f1 prompt
        banner = drain(10.0, stop_pat=b"0 > ")
        print(f"[{label}] OF banner len={len(banner)}, got prompt={'0 > ' in banner.decode('latin1', 'ignore')}")
        probe_out = bytearray(banner)

        if b"0 > " in banner:
            for pc in [
                "dev / .properties",
                "dev /cpus ls",
                "dev /pci ls",
                "dev /pci/mac-io ls",
                "devalias",
            ]:
                send_str(pc + "\r")
                probe_out.extend(drain(1.0, stop_pat=b"0 > "))
            ofw_probe = probe_out.decode("latin1", errors="replace")

            # Load Copland OF booter script (ofpt_4177.txt)
            ofpt_path = ofpt_dir / "ofpt_4177.txt"
            if ofpt_path.exists():
                print(f"[{label}] Injecting ofpt_4177.txt into Gossamer OF 2.0f1...")
                for ln in ofpt_path.read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
                    ln = ln.strip()
                    if not ln or ln.startswith("\\"):
                        continue
                    send_str(ln + "\r", delay=0.002)
                    drain(0.05)
                drain(0.3)

            # Set load-base 600000 and attempt Copland boot from MeshHeathrow SCSI!
            send_str("setenv load-base 600000\r")
            drain(0.3)
            # Determine scsi alias from devalias
            scsi_target = "scsi/sd@0"
            if "scsi-int" in ofw_probe and "\nscsi " not in ofw_probe:
                scsi_target = "scsi-int/sd@0"
            print(f"[{label}] Issuing Copland boot: '\" {scsi_target}\" try'")
            send_str(f'" {scsi_target}" try\r')
            boot_t0 = time.time()

            # Monitor boot window
            shot_times = [8.0, 20.0, 35.0]
            next_shot = 0
            boot_buf = bytearray()
            while time.time() - boot_t0 < boot_window:
                if proc.poll() is not None:
                    print(f"[{label}] DingusPPC exited rc={proc.returncode} at t={time.time()-boot_t0:.2f}s")
                    break
                chunk = drain(0.4, handle_llnub=True)
                boot_buf.extend(chunk)
                elapsed = time.time() - boot_t0
                if next_shot < len(shot_times) and elapsed >= shot_times[next_shot]:
                    p_png = out_dir / f"{label}_t{int(shot_times[next_shot]):02d}s.png"
                    if save_frame_png(p_png, bmp_path):
                        shots.append(str(p_png))
                        print(f"[{label}] Saved screenshot: {p_png.name}")
                    next_shot += 1
            boot_out = boot_buf.decode("latin1", errors="replace")
        else:
            ofw_probe = banner.decode("latin1", errors="replace")
            time.sleep(10.0)
            p_png = out_dir / f"{label}_no_ofw.png"
            if save_frame_png(p_png, bmp_path):
                shots.append(str(p_png))
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
        log_f.close()
        if s is not None:
            try:
                s.close()
            except Exception:
                pass

    cat_after = count_hfs_catalog_records(scratch)
    mdb_after = snapshot_mdb(scratch)
    serial_path = out_dir / f"{label}_serial.txt"
    serial_path.write_bytes(raw_rx)

    result = {
        "label": label,
        "rom": rom_path.name,
        "ram_mb": ram_mb,
        "proc_rc": proc.returncode,
        "serial_bytes": len(raw_rx),
        "llnub_events": llnub_events,
        "cat_before": cat_before,
        "cat_after": cat_after,
        "mdb_changed": mdb_before != mdb_after,
        "shots": shots,
        "dingusppc_log": str(dlog_path),
        "serial_log": str(serial_path),
        "ofw_probe": ofw_probe,
        "boot_output": boot_out,
    }
    res_path = out_dir / f"{label}_result.json"
    res_path.write_text(json.dumps(result, indent=2))
    print(f"[{label}] Complete! serial={len(raw_rx)} B, llnub={len(llnub_events)}, cat={cat_before}->{cat_after}, shots={len(shots)}")
    return result


if __name__ == "__main__":
    rom_v1 = Path("artifacts/copland_emu/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM").resolve()
    run_gossamer_ofw_copland_test(rom_v1, "gossamer_79D68D63_ofw_copland_scsi", ram_mb=64, boot_window=38.0)
