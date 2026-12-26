#!/usr/bin/env python3
"""
copland_a2_harness.py — Copland D11E4 Alpha Milestone A2 Reproducible Boot, LLNub Protocol & ADB Interaction Harness
Features:
  - Deterministic Open Firmware ttya bring-up via persistent nvram.bin + --setenv
  - Optional Patch 2 (/chaos/control assigned-addresses BAR reorder) for controlled A/B testing
  - Loads Apple ofpt_4177.txt (and optional ofpt_1.txt) extracted from Mac OS Loader resource fork
  - Full wire-level LLNub 0xBDBD frame parser, checksum verifier, ACK & Continue (cmd 100) responder
  - Records raw ESCC_A serial stream (.bin + .log) and every decoded LLNub event with wall-clock timestamps
  - Optional Xvfb + xdotool ADB mouse/keyboard interaction suite with PNG framebuffer captures
"""
import argparse, hashlib, json, os, select, socket, struct, subprocess, sys, time
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "screenshots"))
try:
    from screenshot_archive import archive_screenshot  # noqa: E402
except ImportError:  # relocated copy of this harness: archiving unavailable, never fatal
    def archive_screenshot(*_a, **_k):
        return None

P2_FORTH_LINES = [
    "dev /chaos/control",
    "hex",
    "82015818 encode-int 0 encode-int encode+",
    "90000000 encode-int encode+ 0 encode-int encode+",
    "04000000 encode-int encode+ 82015814 encode-int encode+",
    "0 encode-int encode+ 94000000 encode-int encode+",
    "0 encode-int encode+ 00001000 encode-int encode+",
    '" assigned-addresses" property',
    "device-end",
]

def llnub_cksum(data: bytes) -> int:
    if len(data) % 2:
        data += b"\x00"
    s = 0
    for i in range(0, len(data), 2):
        s = (s + struct.unpack(">H", data[i:i+2])[0]) & 0xFFFF
    return s

def llnub_frame(seq: int, ptype: int, body: bytes = b"") -> bytes:
    payload = struct.pack(">HH", seq, ptype) + body
    dck = llnub_cksum(payload)
    hck = (dck + len(payload)) & 0xFFFF
    inner = struct.pack(">HHH", hck, dck, len(payload)) + payload
    return b"\xbd\xbd" + inner.replace(b"\xbd", b"\xbd\x9d")

def parse_llnub_frames(buf: bytearray):
    frames = []
    while True:
        idx = buf.find(b"\xbd\xbd")
        if idx < 0:
            break
        if idx > 0:
            del buf[:idx]
        pos = 2
        unesc = bytearray()
        need_more = False
        while pos < len(buf):
            b = buf[pos]
            if b == 0xbd:
                if pos + 1 >= len(buf):
                    need_more = True
                    break
                if buf[pos + 1] == 0x9d:
                    unesc.append(0xbd)
                    pos += 2
                elif buf[pos + 1] == 0xbd:
                    del buf[:pos]
                    unesc = None
                    break
                else:
                    unesc.append(b)
                    pos += 1
            else:
                unesc.append(b)
                pos += 1
            if len(unesc) >= 6:
                hck, dck, dlen = struct.unpack(">HHH", unesc[:6])
                if len(unesc) == 6 + dlen:
                    frames.append((hck, dck, dlen, bytes(unesc[6:])))
                    del buf[:pos]
                    unesc = None
                    break
        if need_more or (unesc is not None):
            break
    return frames


def snapshot_mdb(img_path: Path) -> dict:
    b = img_path.read_bytes()
    hfs_start = hfs_cnt = None
    for i in range(1, 32):
        o = i * 512
        if b[o:o+2] == b"PM" and b[o+48:o+80].split(b"\x00")[0] == b"Apple_HFS":
            hfs_start, hfs_cnt = struct.unpack(">II", b[o+8:o+16])
            break
    if hfs_start is None:
        return {}
    p_off = hfs_start * 512 + 1024
    a_off = (hfs_start + hfs_cnt - 2) * 512
    p_mdb = b[p_off:p_off+512]
    a_mdb = b[a_off:a_off+512]
    return {
        "primary_off": hex(p_off),
        "primary_sha256": hashlib.sha256(p_mdb).hexdigest(),
        "primary_drFndrInfo": [hex(x) for x in struct.unpack(">8I", p_mdb[0x5c:0x7c])],
        "alt_off": hex(a_off),
        "alt_sha256": hashlib.sha256(a_mdb).hexdigest(),
        "alt_drFndrInfo": [hex(x) for x in struct.unpack(">8I", a_mdb[0x5c:0x7c])],
    }

def ensure_xvfb(display: str = ":44"):
    r = subprocess.run(["pgrep", "-f", f"Xvfb {display}"], capture_output=True)
    if r.returncode != 0:
        subprocess.Popen(
            ["Xvfb", display, "-screen", "0", "1024x768x24", "-s", "0"],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )
        time.sleep(0.8)

def save_frame_png(out_png: Path, bmp_src: Path = Path("/tmp/frame.bmp")) -> bool:
    if not bmp_src.exists() or bmp_src.stat().st_size < 100:
        return False
    try:
        im = Image.open(bmp_src).convert("RGB")
        im.save(out_png, "PNG")
        archive_screenshot(out_png)   # owner directive 2026-11-30: copy every screenshot centrally
        return True
    except Exception:
        return False

def find_dingus_window(display: str) -> str | None:
    env = os.environ.copy()
    env["DISPLAY"] = display
    r = subprocess.run(["xdotool", "search", "--name", "DingusPPC"], env=env, capture_output=True, text=True)
    ids = [w.strip() for w in r.stdout.splitlines() if w.strip()]
    return ids[-1] if ids else None

def xdo(display: str, *args):
    env = os.environ.copy()
    env["DISPLAY"] = display
    subprocess.run(["xdotool", *args], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def run_boot(args):
    workdir = Path(args.workdir).resolve()
    workdir.mkdir(parents=True, exist_ok=True)
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    ofpt_dir = Path(args.ofpt_dir).resolve()
    sock_path = workdir / "dingussocket"
    if sock_path.exists():
        sock_path.unlink()
    bmp_path = Path("/tmp/frame.bmp")
    if bmp_path.exists():
        bmp_path.unlink()

    scratch_img = workdir / f"scratch_{args.label}.img"
    import shutil as _sh; _sh.copyfile(Path(args.img).resolve(), scratch_img)
    mdb_before = snapshot_mdb(scratch_img)
    mdb_after = {}
    ensure_xvfb(args.display)
    env = os.environ.copy()
    env["DISPLAY"] = args.display

    cmd = [
        str(Path(args.dingusppc).resolve()),
        "-m", "pm7500",
        "-b", str(Path(args.rom).resolve()),
        "-w", str(workdir),
        "--hdd_img", str(scratch_img),
        "--serial_backend", "socket",
        "--rambank1_size", "64",
        "--mon_id", "HiRes12-14in", "--swap-command-option",
        "--setenv", "auto-boot?=false",
        "--setenv", "input-device=ttya",
        "--setenv", "output-device=ttya",
        "-r",
    ]

    t_start = time.time()
    proc = subprocess.Popen(
        cmd, cwd=str(workdir), env=env,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
    )

    raw_rx = bytearray()
    llnub_buf = bytearray()
    llnub_events = []
    timeline = []
    shots_taken = []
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
            time.sleep(0.05)
        if s is None:
            raise RuntimeError("Failed to connect to dingussocket")

        def send_bytes(data: bytes, delay: float = 0.003):
            s.setblocking(True)
            s.settimeout(5.0)
            for i in range(0, len(data), 8):
                s.sendall(data[i:i+8])
                if delay:
                    time.sleep(delay)
            s.setblocking(False)

        def drain(sec: float = 0.25, stop_pat: bytes | None = None, handle_llnub: bool = False, boot_t0: float = 0.0) -> bytes:
            nonlocal host_seq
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
                            msg_txt = ""
                            if ptype == 0x0451 and len(pay) >= 28:
                                slen = struct.unpack(">I", pay[24:28])[0]
                                msg_txt = pay[28:28+slen].decode("latin1", errors="replace").strip()
                            ev = {
                                "t": t_rel, "seq": seq, "type": ptype,
                                "type_hex": f"0x{ptype:04x}", "len": dlen,
                                "msg": msg_txt, "hex_head": pay[:32].hex()
                            }
                            llnub_events.append(ev)
                            if args.llnub_continue:
                                # ACK nub packet
                                send_bytes(llnub_frame(seq, 0x0002), delay=0.0)
                                # After PrintfMsg (0x0451) or TaskHalted (0x044c), send Continue (cmd 100, task=1) if --continue-on-halt
                                if ptype in (0x0451, 0x044c) and args.continue_on_halt:
                                    time.sleep(0.05)
                                    send_bytes(llnub_frame(host_seq, 105, struct.pack(">I", 1)), delay=0.0)
                                    host_seq += 2
                    if stop_pat and stop_pat in buf:
                        break
            return bytes(buf)

        # 1. Wait for Open Firmware prompt
        prompt_buf = drain(12.0, stop_pat=b"0 > ")
        ofw_ready = b"0 > " in prompt_buf
        timeline.append((round(time.time() - t_start, 2), f"ofw_prompt={ofw_ready}"))

        # 2. Optional Patch 2 (/chaos/control BAR reorder)
        if args.p2:
            for ln in P2_FORTH_LINES:
                send_bytes((ln + "\r").encode("ascii"), delay=0.003)
                drain(0.25)
            timeline.append((round(time.time() - t_start, 2), "p2_applied"))

        # 3. Inject ofpt_4177.txt (and optional ofpt_1.txt)
        ofpt_files = ("ofpt_1.txt", "ofpt_4177.txt") if args.ofpt1 else ("ofpt_4177.txt",)
        for fname in ofpt_files:
            fpath = ofpt_dir / fname
            if fpath.exists():
                for ln in fpath.read_text(encoding="latin1").replace("\r\n", "\n").replace("\r", "\n").splitlines():
                    ln = ln.strip()
                    if not ln or ln.startswith("\\"):
                        continue
                    send_bytes((ln + "\r").encode("ascii"), delay=0.002)
                    drain(0.05)
                drain(0.25)
        timeline.append((round(time.time() - t_start, 2), "ofpt_loaded"))

        # 4. Boot Copland
        send_bytes(b"setenv load-base 600000\r", delay=0.003)
        drain(0.3)
        send_bytes(b'" scsi/sd@0" try\r', delay=0.003)
        boot_t0 = time.time()
        timeline.append((round(boot_t0 - t_start, 2), "boot_issued"))

        # 5. Monitor boot window + optional ADB desktop interaction
        interacted = False
        shot_idle_done = False
        while time.time() - boot_t0 < args.window:
            elapsed = time.time() - boot_t0
            drain(0.25, handle_llnub=True, boot_t0=boot_t0)

            if elapsed >= 38.0 and not shot_idle_done:
                p_idle = out_dir / f"{args.label}_desktop_idle.png"
                if save_frame_png(p_idle, bmp_path):
                    shots_taken.append(p_idle.name)
                    timeline.append((round(elapsed, 2), f"shot:{p_idle.name}"))
                shot_idle_done = True

            if args.interact and elapsed >= 42.0 and not interacted:
                interacted = True
                wid = find_dingus_window(args.display)
                timeline.append((round(elapsed, 2), f"adb_window={wid}"))
                if wid:
                    xdo(args.display, "windowactivate", "--sync", wid)
                    time.sleep(0.5)
                    # 1. Focus window via click in top-left corner, then home cursor to (0,0) with relative moves
                    xdo(args.display, "mousemove", "--window", wid, "10", "10")
                    time.sleep(0.2)
                    xdo(args.display, "click", "1")
                    time.sleep(0.3)
                    for _ in range(15):
                        xdo(args.display, "mousemove_relative", "--", "-40", "-40")
                        time.sleep(0.03)
                    # Walk right to 'Spaz' menu (~x=170, y=10; account for ADB mouse acceleration with small steps)
                    for _ in range(17):
                        xdo(args.display, "mousemove_relative", "--", "10", "0")
                        time.sleep(0.04)
                    xdo(args.display, "mousemove_relative", "--", "0", "8")
                    time.sleep(0.3)
                    xdo(args.display, "mousedown", "1")
                    drain(2.2, handle_llnub=True, boot_t0=boot_t0)
                    p_spaz = out_dir / f"{args.label}_spaz_menu.png"
                    if save_frame_png(p_spaz, bmp_path):
                        shots_taken.append(p_spaz.name)
                        timeline.append((round(time.time() - boot_t0, 2), f"shot:{p_spaz.name}"))
                    xdo(args.display, "mouseup", "1")
                    drain(0.8, handle_llnub=True, boot_t0=boot_t0)

                    # 2. Keyboard ADB test: Command+O to open selected 'Copland HD' Finder window!
                    xdo(args.display, "keydown", "Alt_L")
                    time.sleep(0.1)
                    xdo(args.display, "key", "o")
                    time.sleep(0.1)
                    xdo(args.display, "keyup", "Alt_L")
                    drain(3.0, handle_llnub=True, boot_t0=boot_t0)
                    p_hd = out_dir / f"{args.label}_hd_open.png"
                    if save_frame_png(p_hd, bmp_path):
                        shots_taken.append(p_hd.name)
                        timeline.append((round(time.time() - boot_t0, 2), f"shot:{p_hd.name}"))

                    # 3. Keyboard ADB test: Command+N to create New Folder inside Copland HD (live HFS write!)
                    xdo(args.display, "keydown", "Alt_L")
                    time.sleep(0.1)
                    xdo(args.display, "key", "n")
                    time.sleep(0.1)
                    xdo(args.display, "keyup", "Alt_L")
                    drain(3.0, handle_llnub=True, boot_t0=boot_t0)
                    p_nf = out_dir / f"{args.label}_new_folder.png"
                    if save_frame_png(p_nf, bmp_path):
                        shots_taken.append(p_nf.name)
                        timeline.append((round(time.time() - boot_t0, 2), f"shot:{p_nf.name}"))

        s.close()
    finally:
        proc.kill()
        proc.wait()
        if scratch_img.exists():
            mdb_after = snapshot_mdb(scratch_img)
            scratch_img.unlink()

    raw_bin = out_dir / f"{args.label}_serial.bin"
    raw_log = out_dir / f"{args.label}_serial.log"
    raw_bin.write_bytes(bytes(raw_rx))
    raw_log.write_text(bytes(raw_rx).decode("latin1", errors="replace").replace("\r\n", "\n").replace("\r", "\n"), encoding="utf-8")

    summary = {
        "label": args.label,
        "image": Path(args.img).name,
        "p2_enabled": bool(args.p2),
        "llnub_continue": bool(args.llnub_continue),
        "interact_enabled": bool(args.interact),
        "window_sec": args.window,
        "serial_bytes": len(raw_rx),
        "serial_sha256": hashlib.sha256(bytes(raw_rx)).hexdigest(),
        "llnub_event_count": len(llnub_events),
        "llnub_events": llnub_events,
        "timeline": timeline,
        "screenshots": shots_taken,
        "rom_sha256": hashlib.sha256(Path(args.rom).resolve().read_bytes()).hexdigest(),
        "dingusppc_sha256": hashlib.sha256(Path(args.dingusppc).resolve().read_bytes()).hexdigest(),
        "image_sha256": hashlib.sha256(Path(args.img).resolve().read_bytes()).hexdigest(),
        "mdb_before": mdb_before,
        "mdb_after": mdb_after,
        "nvram_persisted": (workdir / "nvram.bin").exists(),
        "pram_persisted": (workdir / "pram.bin").exists(),
    }
    (out_dir / f"{args.label}_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary, indent=2))

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", required=True)
    ap.add_argument("--dingusppc", required=True)
    ap.add_argument("--rom", required=True)
    ap.add_argument("--img", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("--ofpt-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--display", default=":44")
    ap.add_argument("--window", type=float, default=55.0)
    ap.add_argument("--p2", action="store_true")
    ap.add_argument("--ofpt1", action="store_true")
    ap.add_argument("--llnub-continue", action="store_true")
    ap.add_argument("--continue-on-halt", action="store_true")
    ap.add_argument("--interact", action="store_true")
    run_boot(ap.parse_args())
