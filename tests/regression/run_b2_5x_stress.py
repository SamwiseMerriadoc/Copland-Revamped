#!/usr/bin/env python3
"""
run_b2_5x_stress.py — Runs the comprehensive Alpha escalating stress test (145s desktop_crash_hunt)
FIVE consecutive times on Beta B2 ("Outer Banks", copland_b2_outer_banks.img) across:
  Run 1: PowerPC 601 (baseline)
  Run 2: PowerPC 601 (repeatability)
  Run 3: PowerPC 604e (604-series stress)
  Run 4: PowerPC 750 / G3 (first full escalating G3 stress test)
  Run 5: PowerPC 750 / G3 (G3 repeatability)
Runs full 145.0s if OS survives; if a TLLNub halt/crash fires, completes full active forensic
harvest (SystemInfo 400, CurrentProcess 206, ListNubExtensions 401, ReadRegisters 106, CRASH PNG)
plus 8.0s post-halt drain before advancing to the next run.
"""
import hashlib, json, os, select, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path("artifacts/copland_emu/a2_harness").resolve()))
from copland_a2_harness import (
    P2_FORTH_LINES, llnub_frame, parse_llnub_frames, ensure_xvfb,
    save_frame_png, find_dingus_window, xdo, snapshot_mdb
)
sys.path.insert(0, str(Path("artifacts/copland_emu/a3_stress").resolve()))
from run_a3_stress import count_hfs_catalog_records
sys.path.insert(0, str(Path("artifacts/copland_emu/a4_stress").resolve()))
from run_a4_side_by_side_stress import decode_044d_exception


def run_one_stress(run_idx: int, cpu_model: str, img_src: Path, window: float = 145.0):
    label = f"b2_stress_run{run_idx}_cpu{cpu_model}"
    workdir = Path("artifacts/copland_emu/a2_harness/fixtures").resolve()
    out_dir = Path("artifacts/copland_emu/b2_outer_banks/stress_5x").resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = Path("artifacts/copland_emu/a2_harness/ofpt").resolve()
    dingus = Path("artifacts/copland_emu/dingusppc/build/bin/dingusppc").resolve()
    rom = Path("user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM").resolve()

    scratch = workdir / f"scratch_{label}.img"
    shutil.copyfile(img_src, scratch)
    mdb_before = snapshot_mdb(scratch)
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
    t_start = time.time()
    proc = subprocess.Popen(cmd, cwd=str(workdir), env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    raw_rx = bytearray(); llnub_buf = bytearray(); llnub_events = []; timeline = []; shots = []
    host_seq = 2; halt_t = None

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
            nonlocal host_seq, halt_t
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
                            msg = ""; dec = None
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
                            if ptype in (0x044d, 0x0451, 0x044c) and halt_t is None:
                                halt_t = time.time()
                                timeline.append((t_rel, f"HALT_DETECTED:type=0x{ptype:04x}:msg={msg}"))
                                cp = out_dir / f"{label}_CRASH.png"
                                if save_frame_png(cp, bmp_path): shots.append(cp.name)
                                time.sleep(0.08)
                                for cmd_id, body in ((400, b""), (206, b""), (401, b""), (106, struct.pack(">II", 0x10, 0))):
                                    send_bytes(llnub_frame(host_seq, cmd_id, body), delay=0.0)
                                    host_seq += 2
                                    time.sleep(0.20)
                    if stop_pat and stop_pat in buf: break
            return bytes(buf)

        pbuf = drain(12.0, b"0 > ")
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
        timeline.append((round(boot_t0 - t_start, 2), "boot_issued"))

        stage = 0
        def cmd_key(k):
            xdo(":44", "keydown", "Alt_L"); time.sleep(0.07)
            xdo(":44", "key", k); time.sleep(0.07)
            xdo(":44", "keyup", "Alt_L")

        while time.time() - boot_t0 < window:
            el = time.time() - boot_t0
            drain(0.25, handle_llnub=True, boot_t0=boot_t0)
            if halt_t is not None and (time.time() - halt_t) >= 8.0:
                timeline.append((round(el, 2), "post_halt_8s_drain_complete"))
                break
            if halt_t is not None:
                continue

            if stage == 0 and el >= 38.0:
                stage = 1
                p1 = out_dir / f"{label}_01_desktop.png"
                if save_frame_png(p1, bmp_path): shots.append(p1.name)
                wid = find_dingus_window(":44")
                if wid:
                    xdo(":44", "windowactivate", "--sync", wid); time.sleep(0.3)
                    cmd_key("o")
                    timeline.append((round(el, 2), "phase1:Cmd+O_CoplandHD"))
            elif stage == 1 and el >= 43.0:
                stage = 2
                for idx in range(1, 11):
                    if halt_t is not None: break
                    cmd_key("n"); drain(1.1, handle_llnub=True, boot_t0=boot_t0)
                    xdo(":44", "type", "--delay", "25", f"B2R{run_idx}F{idx:02d}")
                    drain(0.35, handle_llnub=True, boot_t0=boot_t0)
                    xdo(":44", "key", "Return"); drain(0.9, handle_llnub=True, boot_t0=boot_t0)
                if halt_t is None:
                    cmd_key("a"); drain(0.8, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("d"); drain(4.5, handle_llnub=True, boot_t0=boot_t0)
                timeline.append((round(time.time() - boot_t0, 2), "phase2:10x_Cmd+N_plus_Cmd+A_Cmd+D"))
            elif stage == 2 and el >= 76.0:
                stage = 3
                cmd_key("f"); drain(3.0, handle_llnub=True, boot_t0=boot_t0)
                xdo(":44", "type", "--delay", "30", "System"); drain(0.6, handle_llnub=True, boot_t0=boot_t0)
                xdo(":44", "key", "Return"); drain(5.0, handle_llnub=True, boot_t0=boot_t0)
                timeline.append((round(time.time() - boot_t0, 2), "phase3:Cmd+F_Find_System"))
            elif stage == 3 and el >= 90.0:
                stage = 4
                cmd_key("w"); drain(1.2, handle_llnub=True, boot_t0=boot_t0)
                cmd_key("a"); drain(0.8, handle_llnub=True, boot_t0=boot_t0)
                cmd_key("i"); drain(5.0, handle_llnub=True, boot_t0=boot_t0)
                timeline.append((round(time.time() - boot_t0, 2), "phase4:Cmd+A_Cmd+I_GetInfo_flood"))
            elif stage == 4 and el >= 102.0:
                stage = 5
                for _ in range(12):
                    if halt_t is not None: break
                    cmd_key("w"); drain(0.55, handle_llnub=True, boot_t0=boot_t0)
                if halt_t is None:
                    cmd_key("o"); drain(1.5, handle_llnub=True, boot_t0=boot_t0)
                    for idx in range(11, 16):
                        if halt_t is not None: break
                        cmd_key("n"); drain(0.9, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "type", "--delay", "20", f"B2S{run_idx}F{idx:02d}")
                        drain(0.25, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "key", "Return"); drain(0.7, handle_llnub=True, boot_t0=boot_t0)
                if halt_t is None:
                    cmd_key("a"); drain(0.6, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("o"); drain(6.0, handle_llnub=True, boot_t0=boot_t0)
                timeline.append((round(time.time() - boot_t0, 2), "phase5:Cmd+A_Cmd+O_open_all_storm"))
            elif stage == 5 and el >= 138.0:
                stage = 6
                p6 = out_dir / f"{label}_06_survived.png"
                if save_frame_png(p6, bmp_path): shots.append(p6.name)
                timeline.append((round(time.time() - boot_t0, 2), "phase6:SURVIVED_145s"))

        s.close()
    finally:
        proc.kill(); proc.wait()
        mdb_after = snapshot_mdb(scratch)
        cat_after = count_hfs_catalog_records(scratch)
        if scratch.exists(): scratch.unlink()

    (out_dir / f"{label}_serial.bin").write_bytes(bytes(raw_rx))
    crash_ev = next((e for e in llnub_events if e["type_hex"] in ("0x0451", "0x044d", "0x044c")), None)
    summary = {
        "run": run_idx, "label": label, "cpu": cpu_model,
        "halted": crash_ev is not None,
        "crash_t": crash_ev["t"] if crash_ev else None,
        "crash_type": crash_ev["type_hex"] if crash_ev else "NONE (SURVIVED 145s)",
        "crash_msg": crash_ev.get("msg", "") if crash_ev else "",
        "llnub_event_count": len(llnub_events), "llnub_events": llnub_events,
        "catalog_before": cat_before, "catalog_after": cat_after,
        "mdb_converged": mdb_after["primary_sha256"] == mdb_after["alt_sha256"],
        "serial_sha256": hashlib.sha256(bytes(raw_rx)).hexdigest(),
        "screenshots": shots, "timeline": timeline,
    }
    (out_dir / f"{label}_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"[RUN {run_idx}/5 | CPU {cpu_model:>4s}] halted={summary['halted']} | t={summary['crash_t']} | {summary['crash_type']} | msg={summary['crash_msg']!r} | cat={cat_before['total']}->{cat_after['total']} | mdb_conv={summary['mdb_converged']}", flush=True)
    return summary


if __name__ == "__main__":
    img = Path("artifacts/copland_emu/b2_outer_banks/copland_b2_outer_banks.img").resolve()
    plan = [
        (1, "601"),
        (2, "601"),
        (3, "604e"),
        (4, "750"),
        (5, "750"),
    ]
    all_res = []
    for r_idx, cpu in plan:
        all_res.append(run_one_stress(r_idx, cpu, img, window=145.0))
    out = Path("artifacts/copland_emu/b2_outer_banks/b2_5x_stress_report.json")
    out.write_text(json.dumps(all_res, indent=2), encoding="utf-8")
    print("=== ALL 5 BETA B2 STRESS RUNS COMPLETE ===", flush=True)
