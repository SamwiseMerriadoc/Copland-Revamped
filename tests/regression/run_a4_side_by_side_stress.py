#!/usr/bin/env python3
"""
run_a4_side_by_side_stress.py — Full Side-by-Side Debugger-Connected Stress Test & Crash Capture for Alpha A4.
Runs:
  - Side A (a4_sideA_desktop_crash_hunt): 145s escalating Platinum Desktop/Finder/HFS/Duplicate/Find/GetInfo
    crash-hunt stress test on scratch copland_standalone_v3.img connected to uncapped AF_UNIX ESCC_A LLNub.
  - Side B (a4_sideB_injected_toc_crash_autopsy): 25s live boot of A4 TOC-relocated PageAllocator.pef
    injected into scratch copland_standalone_v3.img, capturing full 186B 0x044d exception frame +
    active TLLNub queries (SystemInfo 400, CurrentProcess 206, ListNubExtensions 401, ReadRegisters 106).
"""
import argparse, hashlib, json, os, select, shutil, socket, struct, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path("artifacts/copland_emu/a2_harness").resolve()))
from copland_a2_harness import (
    P2_FORTH_LINES, llnub_frame, parse_llnub_frames, ensure_xvfb,
    save_frame_png, find_dingus_window, xdo, snapshot_mdb
)
sys.path.insert(0, str(Path("artifacts/copland_emu/a3_stress").resolve()))
from run_a3_stress import count_hfs_catalog_records


def decode_044d_exception(pay: bytes) -> dict:
    """Decode Copland NuKernel TLLNub 0x044d (1101) exception report frame."""
    info = {"raw_len": len(pay), "raw_hex": pay.hex()}
    if len(pay) >= 12:
        info["seq"] = struct.unpack(">H", pay[0:2])[0]
        info["ptype"] = f"0x{struct.unpack('>H', pay[2:4])[0]:04x}"
        info["hdr_word0"] = f"0x{struct.unpack('>I', pay[4:8])[0]:08x}"
        info["exc_vector"] = f"0x{struct.unpack('>H', pay[8:10])[0]:04x}"
        info["sub_code"] = f"0x{struct.unpack('>I', pay[10:14])[0]:08x}"
    # Unaligned +2 word table starting at +0x06 (PowerPC register/context words)
    words_p2 = []
    for off in range(6, len(pay) - 3, 4):
        w = struct.unpack(">I", pay[off:off+4])[0]
        words_p2.append({"off": f"+0x{off:02x}", "val": f"0x{w:08x}"})
    info["words_off6"] = words_p2
    return info


def run_side(label: str, img_src: Path, mode: str, window: float):
    workdir = Path("artifacts/copland_emu/a2_harness/fixtures").resolve()
    out_dir = Path("artifacts/copland_emu/a4_stress/runs").resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = Path("artifacts/copland_emu/a2_harness/ofpt").resolve()
    dingus = Path("artifacts/copland_emu/dingusppc/build/bin/dingusppc").resolve()
    rom = Path("user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM").resolve()

    scratch = workdir / f"scratch_{label}.img"
    shutil.copyfile(img_src, scratch)
    mdb_before = snapshot_mdb(scratch)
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
        str(dingus), "-m", "pm7500", "-b", str(rom), "-w", str(workdir),
        "--hdd_img", str(scratch), "--serial_backend", "socket",
        "--rambank1_size", "64", "--mon_id", "HiRes12-14in", "--swap-command-option",
        "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya", "--setenv", "output-device=ttya", "-r"
    ]
    t_start = time.time()
    proc = subprocess.Popen(
        cmd, cwd=str(workdir), env=env,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
    )

    raw_rx = bytearray()
    llnub_buf = bytearray()
    llnub_events = []
    host_tx_log = []
    timeline = []
    shots = []
    host_seq = 2
    probed_on_halt = False
    crash_shot_taken = False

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
            time.sleep(0.05)
        assert s is not None, "Failed to connect to dingussocket"

        def send_bytes(data: bytes, delay: float = 0.003):
            s.setblocking(True)
            s.settimeout(5.0)
            for i in range(0, len(data), 8):
                s.sendall(data[i:i+8])
                if delay:
                    time.sleep(delay)
            s.setblocking(False)

        def send_nub_cmd(ptype: int, body: bytes = b"", note: str = "", boot_t0: float = 0.0):
            nonlocal host_seq
            seq = host_seq
            host_seq += 2
            pkt = llnub_frame(seq, ptype, body)
            send_bytes(pkt, delay=0.0)
            host_tx_log.append({
                "t": round(time.time() - boot_t0, 2),
                "seq": seq, "cmd": ptype, "cmd_hex": f"0x{ptype:04x}",
                "body_hex": body.hex(), "note": note
            })

        def drain(sec: float = 0.25, stop_pat: bytes | None = None, handle_llnub: bool = False, boot_t0: float = 0.0):
            nonlocal probed_on_halt, crash_shot_taken
            buf = bytearray()
            t0 = time.time()
            while time.time() - t0 < sec:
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
                            decoded = None
                            if ptype == 0x0451 and len(pay) >= 28:
                                slen = struct.unpack(">I", pay[24:28])[0]
                                msg = pay[28:28+slen].decode("latin1", errors="replace").strip()
                            elif ptype == 0x044d:
                                decoded = decode_044d_exception(pay)
                            ev = {
                                "t": t_rel, "seq": seq, "type": ptype, "type_hex": f"0x{ptype:04x}",
                                "len": dlen, "msg": msg, "hex": pay.hex()
                            }
                            if decoded:
                                ev["decoded_044d"] = decoded
                            llnub_events.append(ev)
                            # Deduplicate identical retransmissions to keep logs crisp
                            if llnub_events and len(llnub_events) >= 2 and llnub_events[-1]["hex"] == llnub_events[-2]["hex"] and llnub_events[-1]["seq"] == llnub_events[-2]["seq"]:
                                llnub_events.pop()
                                continue
                            # Only ACK target-initiated packets (>= 0x03e8)
                            if ptype >= 0x03e8:
                                send_bytes(llnub_frame(seq, 0x0002), delay=0.0)
                            # On first halt/exception/printf, run full active forensic query sequence!
                            if ptype in (0x044d, 0x0451, 0x044c) and not probed_on_halt:
                                probed_on_halt = True
                                timeline.append((t_rel, f"CRASH_OR_HALT_DETECTED:type=0x{ptype:04x}"))
                                if not crash_shot_taken:
                                    crash_shot_taken = True
                                    cp = out_dir / f"{label}_CRASH_STATE.png"
                                    if save_frame_png(cp, bmp_path):
                                        shots.append(cp.name)
                                time.sleep(0.08)
                                send_nub_cmd(400, b"", "SystemInfo", boot_t0)
                                time.sleep(0.25)
                                send_nub_cmd(206, b"", "CurrentProcess", boot_t0)
                                time.sleep(0.25)
                                send_nub_cmd(401, b"", "ListNubExtensions", boot_t0)
                                time.sleep(0.25)
                                # Query ReadRegisters (106) for halted task 0x10 / 0x01
                                send_nub_cmd(106, struct.pack(">II", 0x00000010, 0x00000000), "ReadRegisters(task=0x10)", boot_t0)
                    if stop_pat and stop_pat in buf:
                        break
            return bytes(buf)

        pbuf = drain(12.0, b"0 > ")
        timeline.append((round(time.time() - t_start, 2), f"ofw_prompt={b'0 > ' in pbuf}"))
        for ln in P2_FORTH_LINES:
            send_bytes((ln + "\r").encode("ascii"), 0.003)
            drain(0.25)
        timeline.append((round(time.time() - t_start, 2), "p2_applied"))

        for ln in (ofpt_dir / "ofpt_4177.txt").read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
            ln = ln.strip()
            if not ln or ln.startswith("\\"):
                continue
            send_bytes((ln + "\r").encode("ascii"), 0.002)
            drain(0.05)
        drain(0.25)
        send_bytes(b"setenv load-base 600000\r", 0.003)
        drain(0.3)
        send_bytes(b'" scsi/sd@0" try\r', 0.003)
        boot_t0 = time.time()
        timeline.append((round(boot_t0 - t_start, 2), "boot_issued"))

        stage = 0
        wid = None

        def cmd_key(k):
            xdo(":44", "keydown", "Alt_L"); time.sleep(0.07)
            xdo(":44", "key", k); time.sleep(0.07)
            xdo(":44", "keyup", "Alt_L")

        while time.time() - boot_t0 < window:
            el = time.time() - boot_t0
            drain(0.25, handle_llnub=True, boot_t0=boot_t0)

            if mode == "desktop_crash_hunt":
                if stage == 0 and el >= 38.0:
                    stage = 1
                    p1 = out_dir / f"{label}_01_desktop.png"
                    if save_frame_png(p1, bmp_path):
                        shots.append(p1.name)
                    wid = find_dingus_window(":44")
                    if wid:
                        xdo(":44", "windowactivate", "--sync", wid)
                        time.sleep(0.3)
                        cmd_key("o")
                        timeline.append((round(el, 2), "phase1:Cmd+O_CoplandHD"))
                elif stage == 1 and el >= 43.0:
                    stage = 2
                    # Rapid 10-folder HFS creation burst
                    for idx in range(1, 11):
                        cmd_key("n")
                        drain(1.1, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "type", "--delay", "25", f"A4Crash{idx:02d}")
                        drain(0.35, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "key", "Return")
                        drain(0.9, handle_llnub=True, boot_t0=boot_t0)
                    # Select All + Duplicate storm!
                    cmd_key("a")
                    drain(0.8, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("d")
                    drain(4.5, handle_llnub=True, boot_t0=boot_t0)
                    p2 = out_dir / f"{label}_02_burst_dup.png"
                    if save_frame_png(p2, bmp_path):
                        shots.append(p2.name)
                    timeline.append((round(time.time() - boot_t0, 2), "phase2:10x_Cmd+N_plus_Cmd+A_Cmd+D_duplicate_storm"))
                elif stage == 2 and el >= 76.0:
                    stage = 3
                    # Launch Copland Find (Cmd+F) and execute live catalog search!
                    cmd_key("f")
                    drain(3.0, handle_llnub=True, boot_t0=boot_t0)
                    xdo(":44", "type", "--delay", "30", "System")
                    drain(0.6, handle_llnub=True, boot_t0=boot_t0)
                    xdo(":44", "key", "Return")
                    drain(5.0, handle_llnub=True, boot_t0=boot_t0)
                    p3 = out_dir / f"{label}_03_find_storm.png"
                    if save_frame_png(p3, bmp_path):
                        shots.append(p3.name)
                    timeline.append((round(time.time() - boot_t0, 2), "phase3:Cmd+F_Find_System_search"))
                elif stage == 3 and el >= 90.0:
                    stage = 4
                    # Close Find, return to Copland HD, massive Get Info flood!
                    cmd_key("w")
                    drain(1.2, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("a")
                    drain(0.8, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("i")
                    drain(5.0, handle_llnub=True, boot_t0=boot_t0)
                    p4 = out_dir / f"{label}_04_getinfo_flood.png"
                    if save_frame_png(p4, bmp_path):
                        shots.append(p4.name)
                    timeline.append((round(time.time() - boot_t0, 2), "phase4:Cmd+A_Cmd+I_massive_GetInfo_flood"))
                elif stage == 4 and el >= 102.0:
                    stage = 5
                    # Aggressive window/folder/trash churn
                    for _ in range(12):
                        cmd_key("w")
                        drain(0.55, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("o")
                    drain(1.5, handle_llnub=True, boot_t0=boot_t0)
                    for idx in range(11, 16):
                        cmd_key("n")
                        drain(0.9, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "type", "--delay", "20", f"A4Storm{idx:02d}")
                        drain(0.25, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "key", "Return")
                        drain(0.7, handle_llnub=True, boot_t0=boot_t0)
                    # Trigger Cmd+A + Cmd+O (open ALL selected folders simultaneously!)
                    cmd_key("a")
                    drain(0.6, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("o")
                    drain(6.0, handle_llnub=True, boot_t0=boot_t0)
                    p5 = out_dir / f"{label}_05_open_all_storm.png"
                    if save_frame_png(p5, bmp_path):
                        shots.append(p5.name)
                    timeline.append((round(time.time() - boot_t0, 2), "phase5:Cmd+A_Cmd+O_open_all_window_storm"))
                elif stage == 5 and el >= 138.0:
                    stage = 6
                    p6 = out_dir / f"{label}_06_post_soak.png"
                    if save_frame_png(p6, bmp_path):
                        shots.append(p6.name)
                    timeline.append((round(time.time() - boot_t0, 2), "phase6:final_post_soak_shot"))

        s.close()
    finally:
        proc.kill()
        proc.wait()
        mdb_after = snapshot_mdb(scratch)
        cat_after = count_hfs_catalog_records(scratch)
        if scratch.exists():
            scratch.unlink()

    (out_dir / f"{label}_serial.bin").write_bytes(bytes(raw_rx))
    (out_dir / f"{label}_serial.log").write_text(
        bytes(raw_rx).decode("latin1", errors="replace").replace("\r\n", "\n").replace("\r", "\n"),
        encoding="utf-8"
    )
    summary = {
        "label": label, "mode": mode, "source_image": img_src.name, "window_sec": window,
        "serial_bytes": len(raw_rx), "serial_sha256": hashlib.sha256(bytes(raw_rx)).hexdigest(),
        "llnub_event_count": len(llnub_events), "llnub_events": llnub_events,
        "host_tx_log": host_tx_log,
        "catalog_before": cat_before, "catalog_after": cat_after,
        "mdb_before": mdb_before, "mdb_after": mdb_after,
        "screenshots": shots, "timeline": timeline,
    }
    (out_dir / f"{label}_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"=== COMPLETED {label}: llnub_events={len(llnub_events)}, host_tx={len(host_tx_log)}, cat={cat_before['total']}->{cat_after['total']}, shots={shots} ===")
    return summary


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--side", choices=["A", "B", "both"], default="both")
    args = ap.parse_args()
    golden = Path("artifacts/copland_emu/copland_standalone_v3.img").resolve()
    if args.side in ("B", "both"):
        # Build fresh A4 TOC-relocated PageAllocator.pef injected image
        inj_img = Path("artifacts/copland_emu/a4_stress/a4_toc_pagealloc_test.img").resolve()
        inj_img.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(golden, inj_img)
        subprocess.run([
            "python3", "artifacts/copland_emu/a1_toolchain/hfs_inject_pef.py",
            str(inj_img), "PageAllocator",
            "artifacts/copland_emu/a1_toolchain/build/PageAllocator.pef"
        ], check=True)
        run_side("a4_sideB_injected_toc_crash_autopsy", inj_img, mode="boot_autopsy", window=22.0)
        if inj_img.exists():
            inj_img.unlink()
    if args.side in ("A", "both"):
        run_side("a4_sideA_desktop_crash_hunt", golden, mode="desktop_crash_hunt", window=145.0)
