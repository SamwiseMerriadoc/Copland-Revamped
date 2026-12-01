#!/usr/bin/env python3
"""qmon.py CMD [CMD...]: send QEMU HMP monitor commands to the 68K reference (mon.sock), print replies."""
import os, socket, sys, time
from pathlib import Path
WORK = Path(os.environ.get("S755_68K_WORK", Path(__file__).resolve().parents[3] / "build/s755_ref68k"))
SOCK = str(WORK / "mon.sock")
def hmp(*cmds, delay=0.05):
    s = socket.socket(socket.AF_UNIX); s.connect(SOCK); s.settimeout(2)
    out = b""
    def drain():
        nonlocal out
        try:
            while True:
                b = s.recv(65536)
                if not b: break
                out += b
                if out.endswith(b"(qemu) "): break
        except socket.timeout: pass
    drain()
    for c in cmds:
        s.sendall(c.encode() + b"\n"); time.sleep(delay); drain()
    s.close(); return out.decode(errors="replace")
if __name__ == "__main__":
    print(hmp(*sys.argv[1:]))
