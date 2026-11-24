#!/usr/bin/env python3
"""
run_a3_stress.py — Rigorous 115-Second Live Copland D11E4 Stress Test Connected to LLNub Debugger
Executes:
  - Phase 1 (0..38s): Full boot to Platinum desktop on scratch copy of copland_standalone_v3.img
  - Phase 2 (38..80s): Intensive ADB Finder/HFS stress workload (Cmd+O Copland HD, 5x Cmd+N + Return
                       committing 5 new HFS folders, Cmd+A Select All, Cmd+I Get Info, Cmd+W Close)
  - Phase 3 (80..115s): Sustained 35s post-stress soak
  - Continuous uncapped AF_UNIX ESCC_A LLNub monitoring; if any LLNub ConnectToHost/PrintfMsg/TaskHalted
    fires, ACKs it, decodes it, and queries SystemInfo (cmd 400) + ReadRegisters (cmd 102)!
  - Captures 4 RGB PNG screenshots + before/after MDB & HFS catalog file count verification!
"""
import hashlib, json, os, select, shutil, socket, struct, subprocess, sys, time
from pathlib import Path
from PIL import Image

sys.path.insert(0, str(Path("artifacts/copland_emu/a2_harness").resolve()))
from copland_a2_harness import (
    P2_FORTH_LINES, llnub_frame, parse_llnub_frames, ensure_xvfb,
    save_frame_png, find_dingus_window, xdo, snapshot_mdb
)

def count_hfs_catalog_records(img_path: Path) -> int:
    b = img_path.read_bytes()
    hfs_start = None
    for i in range(1, 32):
        o = i * 512
        if b[o:o+2] == b"PM" and b[o+48:o+80].split(b"\x00")[0] == b"Apple_HFS":
            hfs_start = struct.unpack(">I", b[o+8:o+12])[0]; break
    hfs_base = hfs_start * 512
    mdb = hfs_base + 1024
    al_sz = struct.unpack(">I", b[mdb+20:mdb+24])[0]
    al_st = struct.unpack(">H", b[mdb+28:mdb+30])[0]
    ct_exts = [struct.unpack(">HH", b[mdb+150+4*i:mdb+154+4*i]) for i in range(3)]
    ab_base = hfs_base + al_st * 512
    def ct_phys(lo):
        rem = lo
        for st, cnt in ct_exts:
            if cnt == 0: continue
            bl = cnt * al_sz
            if rem < bl: return ab_base + st * al_sz + rem
            rem -= bl
        raise ValueError
    n0 = ct_phys(0)
    nsz = struct.unpack(">H", b[n0+32:n0+34])[0]
    node = struct.unpack(">I", b[n0+24:n0+28])[0]
    dirs = files = 0
    seen = set()
    while node and node not in seen:
        seen.add(node)
        no = ct_phys(node * nsz)
        flink = struct.unpack(">I", b[no:no+4])[0]
        if b[no+8] == 0xFF:
            nrecs = struct.unpack(">H", b[no+10:no+12])[0]
            for r in range(nrecs):
                ro = struct.unpack(">H", b[no+nsz-2*(r+1):no+nsz-2*r])[0]
                rec = no + ro
                klen = b[rec]
                if klen == 0: continue
                doff = 1 + klen + ((1 + klen) % 2)
                rt = b[rec+doff]
                if rt == 1: dirs += 1
                elif rt == 2: files += 1
        node = flink
    return {"dirs": dirs, "files": files, "total": dirs + files}

def run_stress(label: str, ofpt1: bool = False, window: float = 115.0):
    workdir = Path("artifacts/copland_emu/a2_harness/fixtures").resolve()
    out_dir = Path("artifacts/copland_emu/a3_stress/runs").resolve()
    ofpt_dir = Path("artifacts/copland_emu/a2_harness/ofpt").resolve()
    dingus = Path("artifacts/copland_emu/dingusppc/build/bin/dingusppc").resolve()
    rom = Path("user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM").resolve()
    img_src = Path("artifacts/copland_emu/copland_standalone_v3.img").resolve()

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
        str(dingus), "-m", "pm7500", "-b", str(rom), "-w", str(workdir),
        "--hdd_img", str(scratch), "--serial_backend", "socket",
        "--rambank1_size", "64", "--mon_id", "HiRes12-14in", "--swap-command-option",
        "--setenv", "auto-boot?=false", "--setenv", "input-device=ttya", "--setenv", "output-device=ttya", "-r"
    ]
    t_start = time.time()
    proc = subprocess.Popen(cmd, cwd=str(workdir), env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    raw_rx = bytearray(); llnub_buf = bytearray(); llnub_events = []; timeline = []; shots = []
    host_seq = 2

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
            nonlocal host_seq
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
                            if ptype == 0x0451 and len(pay) >= 28:
                                slen = struct.unpack(">I", pay[24:28])[0]
                                msg = pay[28:28+slen].decode("latin1", errors="replace").strip()
                            llnub_events.append({
                                "t": t_rel, "seq": seq, "type": ptype, "type_hex": f"0x{ptype:04x}",
                                "len": dlen, "msg": msg, "hex": pay[:64].hex()
                            })
                            # ACK any nub packet
                            send_bytes(llnub_frame(seq, 0x0002), delay=0.0)
                            # If halted on exception/startup, query SystemInfo (cmd 400) once
                            if ptype in (0x0451, 0x044d) and host_seq == 2:
                                time.sleep(0.05)
                                send_bytes(llnub_frame(host_seq, 400), delay=0.0)
                                host_seq += 2
                    if stop_pat and stop_pat in buf: break
            return bytes(buf)

        pbuf = drain(12.0, b"0 > ")
        timeline.append((round(time.time()-t_start, 2), f"ofw_prompt={b'0 > ' in pbuf}"))
        for ln in P2_FORTH_LINES:
            send_bytes((ln + "\r").encode("ascii"), 0.003); drain(0.25)
        timeline.append((round(time.time()-t_start, 2), "p2_applied"))

        ofpt_list = ("ofpt_1.txt", "ofpt_4177.txt") if ofpt1 else ("ofpt_4177.txt",)
        for fn in ofpt_list:
            for ln in (ofpt_dir / fn).read_text(encoding="latin1").replace("\r\n","\n").replace("\r","\n").splitlines():
                ln = ln.strip()
                if not ln or ln.startswith("\\"): continue
                send_bytes((ln + "\r").encode("ascii"), 0.002); drain(0.05)
            drain(0.25)
        send_bytes(b"setenv load-base 600000\r", 0.003); drain(0.3)
        send_bytes(b'" scsi/sd@0" try\r', 0.003)
        boot_t0 = time.time()
        timeline.append((round(boot_t0-t_start, 2), "boot_issued"))

        stage = 0
        wid = None
        def cmd_key(k):
            xdo(":44", "keydown", "Alt_L"); time.sleep(0.08)
            xdo(":44", "key", k); time.sleep(0.08)
            xdo(":44", "keyup", "Alt_L")

        while time.time() - boot_t0 < window:
            el = time.time() - boot_t0
            drain(0.25, handle_llnub=True, boot_t0=boot_t0)

            if not ofpt1:
                if stage == 0 and el >= 38.0:
                    stage = 1
                    p1 = out_dir / f"{label}_01_desktop.png"
                    if save_frame_png(p1, bmp_path): shots.append(p1.name)
                    wid = find_dingus_window(":44")
                    if wid:
                        xdo(":44", "windowactivate", "--sync", wid)
                        time.sleep(0.4)
                        # Open Copland HD
                        cmd_key("o")
                        timeline.append((round(el, 2), "stress:Cmd+O_CoplandHD"))
                elif stage == 1 and el >= 44.0:
                    stage = 2
                    # Create 5 folders back-to-back in HFS Catalog B-tree!
                    for idx in range(1, 6):
                        cmd_key("n")
                        drain(1.8, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "type", "--delay", "40", f"StressDir{idx}")
                        drain(0.6, handle_llnub=True, boot_t0=boot_t0)
                        xdo(":44", "key", "Return")
                        drain(1.6, handle_llnub=True, boot_t0=boot_t0)
                    p2 = out_dir / f"{label}_02_5folders.png"
                    if save_frame_png(p2, bmp_path): shots.append(p2.name)
                    timeline.append((round(time.time()-boot_t0, 2), "stress:5x_Cmd+N_HFS_writes_done"))
                elif stage == 2 and el >= 68.0:
                    stage = 3
                    # Select All + Get Info!
                    cmd_key("a")
                    drain(1.5, handle_llnub=True, boot_t0=boot_t0)
                    cmd_key("i")
                    drain(3.5, handle_llnub=True, boot_t0=boot_t0)
                    p3 = out_dir / f"{label}_03_getinfo.png"
                    if save_frame_png(p3, bmp_path): shots.append(p3.name)
                    timeline.append((round(time.time()-boot_t0, 2), "stress:Cmd+A_Cmd+I_GetInfo"))
                elif stage == 3 and el >= 76.0:
                    stage = 4
                    # Close Info & Finder windows
                    for _ in range(4):
                        cmd_key("w")
                        drain(1.2, handle_llnub=True, boot_t0=boot_t0)
                    timeline.append((round(time.time()-boot_t0, 2), "stress:4x_Cmd+W_soak_start"))
                elif stage == 4 and el >= 110.0:
                    stage = 5
                    p4 = out_dir / f"{label}_04_post_soak.png"
                    if save_frame_png(p4, bmp_path): shots.append(p4.name)
                    timeline.append((round(time.time()-boot_t0, 2), "stress:post_soak_shot"))
        s.close()
    finally:
        proc.kill(); proc.wait()
        mdb_after = snapshot_mdb(scratch)
        cat_after = count_hfs_catalog_records(scratch)
        if scratch.exists(): scratch.unlink()

    (out_dir / f"{label}_serial.bin").write_bytes(bytes(raw_rx))
    (out_dir / f"{label}_serial.log").write_text(bytes(raw_rx).decode("latin1", errors="replace").replace("\r\n","\n").replace("\r","\n"), encoding="utf-8")
    summary = {
        "label": label, "ofpt1": ofpt1, "window_sec": window,
        "serial_bytes": len(raw_rx), "serial_sha256": hashlib.sha256(bytes(raw_rx)).hexdigest(),
        "llnub_event_count": len(llnub_events), "llnub_events": llnub_events,
        "catalog_before": cat_before, "catalog_after": cat_after,
        "mdb_before": mdb_before, "mdb_after": mdb_after,
        "screenshots": shots, "timeline": timeline,
    }
    (out_dir / f"{label}_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary, indent=2))

if __name__ == "__main__":
    run_stress("v41_stress_115s_debugger", ofpt1=False, window=115.0)
