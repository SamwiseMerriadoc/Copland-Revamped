#!/usr/bin/env python3
"""
run_b2_cpu_matrix.py — Beta Milestone B2 ("Outer Banks") Live PowerPC CPU Expansion Matrix
Tests Copland D11E4 Beta B2 ("Outer Banks") across all four PowerPC CPU models supported on pm7500:
  - 601  (MPC601, baseline)
  - 604  (MPC604)
  - 604e (MPC604e)
  - 750  (MPC750 / PowerPC G3 — experimental G3 exploration!)
Captures Open Firmware device tree /cpus probe, live TLLNub telemetry, and RGB desktop/crash screenshots.
"""
import hashlib, json, os, select, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path("artifacts/copland_emu/a2_harness").resolve()))
from copland_a2_harness import (
    P2_FORTH_LINES, llnub_frame, parse_llnub_frames, ensure_xvfb,
    save_frame_png, snapshot_mdb
)
sys.path.insert(0, str(Path("artifacts/copland_emu/a3_stress").resolve()))
from run_a3_stress import count_hfs_catalog_records
sys.path.insert(0, str(Path("artifacts/copland_emu/a4_stress").resolve()))
from run_a4_side_by_side_stress import decode_044d_exception


def run_cpu_test(cpu_model: str, img_src: Path, window: float = 44.0):
    label = f"b2_outer_banks_cpu_{cpu_model}"
    workdir = Path("artifacts/copland_emu/a2_harness/fixtures").resolve()
    out_dir = Path("artifacts/copland_emu/b2_outer_banks/runs").resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = Path("artifacts/copland_emu/a2_harness/ofpt").resolve()
    dingus = Path("artifacts/copland_emu/dingusppc/build/bin/dingusppc").resolve()
    rom = Path("user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM").resolve()

    scratch = workdir / f"scratch_{label}.img"
    shutil.copyfile(img_src, scratch)
    cat_before = count_hfs_catalog_records(scratch)

    sock_path = workdir / "dingussocket"
    if sock_path.exists(): sock_path.unlink()
    bmp_path = Path("/tmp/frame.bmp")
    if bmp_path.exists(): bmp_path.unlink()

    ensure_xvfb(":44")
    env = os.environ.copy(); env["DISPLAY"] = ":44"
    cmd = [
        str(dingus), "-m", "pm7500", "--cpu", cpu_model, "-b", str(rom), "-w", str(workdir),
        "--hdd_img", str(scratch), "--serial_backend", "socket",
        "--rambank1_size", "64", "--mon_id", "HiRes12-14in", "--swap-command-option",
        "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya", "--setenv", "output-device=ttya", "-r"
    ]
    proc = subprocess.Popen(cmd, cwd=str(workdir), env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    raw_rx = bytearray(); llnub_buf = bytearray(); llnub_events = []; shots = []; ofw_probe = ""
    host_seq = 2; probed = False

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

        def drain(sec: float = 0.25, stop_pat: bytes | None = None, handle_llnub: bool = False, boot_t0: float = 0.0):
            nonlocal host_seq, probed
            buf = bytearray(); t0 = time.time()
            while time.time() - t0 < sec:
                r, _, _ = select.select([s], [], [], 0.05)
                if r:
                    c = s.recv(4096)
                    if not c: break
                    buf.extend(c); raw_rx.extend(c)
                    if handle_llnub:
                        llnub_buf.extend(c)
                        for hck, dck, dlen, pay in parse_llnub_frames(llnub_buf):
                            seq, ptype = struct.unpack(">HH", pay[:4])
                            t_rel = round(time.time() - boot_t0, 2)
                            msg = ""
                            dec = None
                            if ptype == 0x0451 and len(pay) >= 28:
                                plen = pay[26] if len(pay) > 26 else 0
                                msg = pay[27:27+plen].decode("latin1", errors="replace").strip()
                            elif ptype == 0x044d:
                                dec = decode_044d_exception(pay)
                            ev = {"t": t_rel, "seq": seq, "type": ptype, "type_hex": f"0x{ptype:04x}", "len": dlen, "msg": msg, "hex": pay.hex()}
                            if dec: ev["decoded_044d"] = dec
                            if llnub_events and llnub_events[-1]["hex"] == ev["hex"] and llnub_events[-1]["seq"] == ev["seq"]:
                                continue
                            llnub_events.append(ev)
                            if ptype >= 0x03e8:
                                send_bytes(llnub_frame(seq, 0x0002), delay=0.0)
                            if ptype in (0x044d, 0x0451, 0x044c) and not probed:
                                probed = True
                                cp = out_dir / f"{label}_CRASH.png"
                                if save_frame_png(cp, bmp_path): shots.append(cp.name)
                                time.sleep(0.08)
                                send_bytes(llnub_frame(host_seq, 400), delay=0.0); host_seq += 2
                                time.sleep(0.20)
                                send_bytes(llnub_frame(host_seq, 401), delay=0.0); host_seq += 2
                    if stop_pat and stop_pat in buf: break
            return bytes(buf)

        pbuf = drain(12.0, b"0 > ")
        ofw_ok = b"0 > " in pbuf
        # Probe OFW /cpus & hardware tree on 601 and 750
        if ofw_ok:
            send_bytes(b"dev / ls\r", 0.003)
            ofw_probe = drain(1.2).decode("latin1", errors="replace")
            for ln in P2_FORTH_LINES:
                send_bytes((ln + "\r").encode("ascii"), 0.003); drain(0.20)
            for ln in (ofpt_dir / "ofpt_4177.txt").read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
                ln = ln.strip()
                if not ln or ln.startswith("\\"): continue
                send_bytes((ln + "\r").encode("ascii"), 0.002); drain(0.04)
            drain(0.20)
            send_bytes(b"setenv load-base 600000\r", 0.003); drain(0.25)
            send_bytes(b'" scsi/sd@0" try\r', 0.003)

        boot_t0 = time.time()
        shot_taken = False
        while time.time() - boot_t0 < window:
            el = time.time() - boot_t0
            drain(0.25, handle_llnub=True, boot_t0=boot_t0)
            if not shot_taken and el >= 40.0:
                shot_taken = True
                sp = out_dir / f"{label}_40s.png"
                if save_frame_png(sp, bmp_path): shots.append(sp.name)
        s.close()
    finally:
        proc.kill(); proc.wait()
        cat_after = count_hfs_catalog_records(scratch)
        if scratch.exists(): scratch.unlink()

    (out_dir / f"{label}_serial.bin").write_bytes(bytes(raw_rx))
    summary = {
        "cpu": cpu_model, "ofw_prompt": ofw_ok, "window_sec": window,
        "serial_bytes": len(raw_rx), "serial_sha256": hashlib.sha256(bytes(raw_rx)).hexdigest(),
        "llnub_event_count": len(llnub_events), "llnub_events": llnub_events,
        "catalog_before": cat_before, "catalog_after": cat_after,
        "screenshots": shots, "ofw_ls_excerpt": ofw_probe[:1200],
    }
    (out_dir / f"{label}_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"[CPU {cpu_model:>4s}] ofw={ofw_ok} | llnub_events={len(llnub_events)} | shots={shots} | serial={len(raw_rx)} B")
    for ev in llnub_events:
        extra = ""
        if ev["type_hex"] == "0x0451": extra = f" msg={ev['msg']!r}"
        elif ev["type_hex"] == "0x044d":
            w = {x["off"]: x["val"] for x in ev["decoded_044d"]["words_off6"]}
            extra = f" exc={ev['decoded_044d']['exc_vector']} PC={w.get('+0x26')} SP={w.get('+0x2a')}"
        print(f"    t={ev['t']:>5.2f}s {ev['type_hex']} len={ev['len']}{extra}")
    return summary


if __name__ == "__main__":
    img = Path("artifacts/copland_emu/b2_outer_banks/copland_b2_outer_banks.img").resolve()
    results = []
    for cpu in ("601", "604", "604e", "750"):
        results.append(run_cpu_test(cpu, img, window=44.0))
    Path("artifacts/copland_emu/b2_outer_banks/b2_cpu_matrix_report.json").write_text(
        json.dumps(results, indent=2), encoding="utf-8"
    )
