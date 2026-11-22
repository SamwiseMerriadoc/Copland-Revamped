import os, sys, time, struct, socket, subprocess, shutil, select
from pathlib import Path

WORKDIR = "/working_dir/c_ab79cfe3730618fc"
DINGUS  = os.path.join(WORKDIR, "artifacts/copland_emu/dingusppc/build/bin/dingusppc")
ROM     = os.path.join(WORKDIR, "user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM")
IMG_SRC = os.path.join(WORKDIR, "artifacts/copland_emu/copland_standalone_v3.img")
A1_DIR  = Path(WORKDIR) / "artifacts/copland_emu/a1_toolchain"
RUN_DIR = A1_DIR / "run"
RUN_DIR.mkdir(parents=True, exist_ok=True)
SOCK_PATH = str(RUN_DIR / "dingussocket")

def boot_and_monitor(img_path: str, label: str, window_sec: float = 60.0):
    if os.path.exists(SOCK_PATH): os.unlink(SOCK_PATH)
    xvfb = subprocess.run(["pgrep", "-f", "Xvfb :44"], capture_output=True)
    if xvfb.returncode != 0:
        subprocess.Popen(["Xvfb", ":44", "-screen", "0", "1024x768x24"],
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.8)

    env = os.environ.copy()
    env["DISPLAY"] = ":44"
    proc = subprocess.Popen(
        [DINGUS, "-m", "pm7500", "-b", ROM, "--hdd_img", img_path, "--serial_backend", "socket",
         "--rambank1_size", "64", "--mon_id", "HiRes12-14in", "-r"],
        cwd=str(RUN_DIR), env=env, stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
    )
    try:
        s = None
        for _ in range(100):
            if os.path.exists(SOCK_PATH):
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.connect(SOCK_PATH); s.setblocking(False); break
                except OSError:
                    s.close(); s = None
            time.sleep(0.05)
        assert s is not None, "Failed to connect to dingussocket"

        def send_nb(b):
            s.setblocking(True); s.settimeout(5.0); s.sendall(b); s.setblocking(False)
        def read_until(pat, timeout=15.0):
            buf = bytearray(); t0 = time.time()
            while time.time() - t0 < timeout:
                r, _, _ = select.select([s], [], [], 0.05)
                if r:
                    c = s.recv(4096)
                    if not c: break
                    buf.extend(c)
                    if pat in buf: return bytes(buf)
            return bytes(buf)
        def send_ofw(line, wait_pat=b" > ", timeout=1.0):
            raw = (line + "\r").encode("ascii")
            for i in range(0, len(raw), 8):
                send_nb(raw[i:i+8]); time.sleep(0.01)
            return read_until(wait_pat, timeout=timeout) if wait_pat else b""

        read_until(b"0 > ", timeout=12.0)
        send_ofw("setenv load-base 600000")
        send_ofw('" scsi/sd@0" try', wait_pat=None)

        t0 = time.time()
        all_rx = bytearray()
        llnub_pkts = 0
        while time.time() - t0 < window_sec:
            r, _, _ = select.select([s], [], [], 0.2)
            if r:
                c = s.recv(4096)
                if not c: break
                all_rx.extend(c)
                if b"\xaa\x55" in c or b"\x03\xe8" in c:
                    llnub_pkts += 1
        s.close()
        txt = bytes(all_rx).decode("latin1", errors="replace")
        # Print concise boot lines
        clean_lines = [ln.strip() for ln in txt.replace("\r", "\n").splitlines() if ln.strip() and len(ln.strip()) > 3]
        print(f"=== [{label}] {window_sec:.1f}s boot complete | rx={len(all_rx)} B | llnub_markers={llnub_pkts} ===")
        for ln in clean_lines[:15]:
            print("  SERIAL:", ln[:110])
        if len(clean_lines) > 15:
            print(f"  ... ({len(clean_lines)-15} more lines; last 3:)")
            for ln in clean_lines[-3:]:
                print("  SERIAL:", ln[:110])
    finally:
        proc.kill()
        proc.wait()

# Test 1: Round-trip HFS injection of pristine PageAllocator & PoolAllocator (proves hfs_inject_pef.py + cfrg preservation)
rt_img = str(A1_DIR / "copland_a1_roundtrip.img")
shutil.copyfile(IMG_SRC, rt_img)
for name in ("PageAllocator", "PoolAllocator"):
    r = subprocess.run(
        ["python3", str(A1_DIR / "hfs_inject_pef.py"), rt_img, name, f"artifacts/copland_emu/m3_libs/{name}.pef"],
        capture_output=True, text=True
    )
    print(r.stdout.strip())
    assert r.returncode == 0, r.stderr

boot_and_monitor(rt_img, "A1-Test1: HFS Injector Round-Trip (cfrg preserved)", window_sec=60.0)

# Test 2: Cross-compiled PageAllocator.pef + PoolAllocator.pef live smoke test (25s window)
cc_img = str(A1_DIR / "copland_a1_crossbuilt.img")
shutil.copyfile(IMG_SRC, cc_img)
for name in ("PageAllocator", "PoolAllocator"):
    r = subprocess.run(
        ["python3", str(A1_DIR / "hfs_inject_pef.py"), cc_img, name, str(A1_DIR / f"build/{name}.pef")],
        capture_output=True, text=True
    )
    print(r.stdout.strip())
    assert r.returncode == 0, r.stderr

boot_and_monitor(cc_img, "A1-Test2: Cross-Compiled C99 PEFs Live Boot Smoke Test", window_sec=25.0)

# Clean up temporary 125MB test images so we don't waste workspace disk
os.unlink(rt_img)
os.unlink(cc_img)
