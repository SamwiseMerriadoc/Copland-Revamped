#!/usr/bin/env python3
"""mp68.py X Y [click|double|down|up|none]: closed-loop pointer control for the 68K reference (QEMU q800).
Captures the framebuffer with the monitor's screendump, finds the classic arrow cursor by template, and
moves it with relative ADB mouse_move steps (small steps keep Mac OS mouse acceleration near 1:1)."""
import sys, time, tempfile
import numpy as np
from PIL import Image
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from qmon import hmp
HERE = Path(__file__).resolve().parent
from qmon import WORK  # noqa: E402
TMP = WORK / ".mp68.ppm"
def frame():
    TMP.unlink(missing_ok=True); hmp(f"screendump {TMP}")
    for _ in range(40):
        if TMP.exists() and TMP.stat().st_size > 0: break
        time.sleep(0.05)
    time.sleep(0.05)
    return np.asarray(Image.open(TMP).convert("L"), dtype=np.int16)
def cands(f):
    blk = f < 70; light = f > 150
    H, W = f.shape
    ok = np.ones((H - 10, W - 10), bool)
    for r in range(8):
        for c in range(r + 1):
            ok &= blk[r:r + H - 10, c:c + W - 10]
        ok &= light[r:r + H - 10, r + 1:r + 1 + W - 10]
    score = np.zeros(ok.shape, np.int16)       # white outline: light above the tip / left of the stem
    score[1:, 1:] += light[0:H - 11, 1:W - 10]
    for r in range(8):
        score[1:, 1:] += light[1 + r:H - 10 + r, 0:W - 11]
    ys, xs = np.nonzero(ok & (score >= 6))
    return list(zip(xs.tolist(), ys.tolist()))
def locate():
    """Find the arrow cursor. With several matches (arrow-shaped artwork such as a tool palette),
    nudge the mouse out and back and keep the match that moved; static artwork never moves."""
    c1 = cands(frame())
    if len(c1) == 1: return c1[0]
    for d in (6, -6):
        hmp(f"mouse_move {d} {d}", delay=0.05)
        c2 = cands(frame())
        moved = [p for p in c2 if p not in c1]
        hmp(f"mouse_move {-d} {-d}", delay=0.05)
        if moved:
            mx, my = moved[0]
            c3 = cands(frame())
            if not c3: return None
            return min(c3, key=lambda p: (p[0] - (mx - d)) ** 2 + (p[1] - (my - d)) ** 2)
    return None
def move(dx, dy, step=3):
    cmds = []
    while dx or dy:
        sx = max(-step, min(step, dx)); sy = max(-step, min(step, dy))
        cmds.append(f"mouse_move {sx} {sy}"); dx -= sx; dy -= sy
    for i in range(0, len(cmds), 20):
        hmp(*cmds[i:i + 20], delay=0.012)
def main():
    tx, ty = int(sys.argv[1]), int(sys.argv[2]); act = sys.argv[3] if len(sys.argv) > 3 else "click"
    ok = False
    for it in range(12):
        pos = locate()
        if pos is None:      # cursor hidden at a screen edge or lost in artwork: nudge it inward, alternating
            move(*[(-60, -60), (60, 60), (-60, 60), (60, -60)][it % 4], 6); continue
        ex, ey = tx - pos[0], ty - pos[1]
        if abs(ex) <= 1 and abs(ey) <= 1: ok = True; break
        move(ex, ey, 3 if max(abs(ex), abs(ey)) < 60 else 6)
    print("at", locate(), "target", (tx, ty), "ok" if ok else "NOT REACHED")
    if act in ("click", "double"):
        for _ in range(2 if act == "double" else 1):
            hmp("mouse_button 1", delay=0.08); hmp("mouse_button 0", delay=0.08)
    elif act == "down": hmp("mouse_button 1")
    elif act == "up": hmp("mouse_button 0")
    return 0 if ok else 1
if __name__ == "__main__":
    raise SystemExit(main())
