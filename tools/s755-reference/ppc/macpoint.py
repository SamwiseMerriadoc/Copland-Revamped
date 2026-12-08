#!/usr/bin/env python3
"""macpoint.py X Y [click|down|up|double|none] [VIAX VIAY]: closed-loop pointer control for the 7.5.5 reference Mac.
Finds the classic arrow cursor by template (rows of 1..8 black pixels under the tip with a light
pixel after each run), then moves the host pointer in 6-px steps by the measured guest/host ratio.
With VIAX VIAY the pointer first goes to that waypoint (for targets whose straight path crosses text
fields, where the cursor becomes an I-beam and the arrow template loses it)."""
import os, subprocess, sys, time, tempfile
import numpy as np
from PIL import Image
ENV = dict(os.environ, DISPLAY=":45")
def sh(*a): return subprocess.run(a, env=ENV, capture_output=True, text=True).stdout
pid = sh("pgrep", "-nx", "dingusppc").strip()
wid = sh("xdotool", "search", "--pid", pid, "--name", "DingusPPC").split()[-1]
tmp = tempfile.mkdtemp()
def frame():
    p = f"{tmp}/f.png"; sh("import", "-window", wid, p)
    return np.asarray(Image.open(p).convert("L"), dtype=np.int16)
def cands():
    f = frame(); blk = f < 70; light = f > 150
    H, W = f.shape
    ok = np.ones((H - 10, W - 10), bool)
    for r in range(8):
        for c in range(r + 1):
            ok &= blk[r:r + H - 10, c:c + W - 10]
        ok &= light[r:r + H - 10, r + 1:r + 1 + W - 10]
    score = np.zeros(ok.shape, np.int16)      # white outline: light above the tip / left of the stem
    score[1:, 1:] += light[0:H - 11, 1:W - 10]
    for r in range(8):
        score[1:, 1:] += light[1 + r:H - 10 + r, 0:W - 11]
    ys, xs = np.nonzero(ok & (score >= 6))
    return list(zip(xs.tolist(), ys.tolist()))
def locate():
    """Arrow cursor position; with several matches (arrow-shaped artwork), nudge the host pointer
    out and back and keep the match that moved."""
    c1 = cands()
    if len(c1) <= 1: return c1[0] if c1 else None
    sh("xdotool", "mousemove_relative", "--", "5", "5"); time.sleep(0.15)
    c2 = cands()
    sh("xdotool", "mousemove_relative", "--", "-5", "-5"); time.sleep(0.15)
    moved = [p for p in c2 if p not in c1]
    if not moved: return c1[0]
    c3 = cands()
    return min(c3, key=lambda p: (p[0] - moved[0][0]) ** 2 + (p[1] - moved[0][1]) ** 2) if c3 else None
def sweep(x0, y0, x1, y1, step):
    x, y = x0, y0
    while (x, y) != (x1, y1):
        x += max(-step, min(step, x1 - x)); y += max(-step, min(step, y1 - y))
        sh("xdotool", "mousemove", "--window", wid, str(x), str(y)); time.sleep(0.012)
# re-home: guest and host both end at (0, 0)
sh("xdotool", "mousemove", "--window", wid, "320", "240"); time.sleep(0.2)
sweep(320, 240, 639, 479, 8); time.sleep(0.2); sweep(639, 479, 0, 0, 8); time.sleep(0.3)
hx, hy = 0, 0
STEP = 6
def move(dx, dy):
    global hx, hy
    n = max(abs(dx), abs(dy)) // STEP + 1
    for i in range(1, n + 1):
        sh("xdotool", "mousemove", "--window", wid, str(hx + dx * i // n), str(hy + dy * i // n)); time.sleep(0.015)
    hx += dx; hy += dy
    # re-centre the host pointer without moving the guest: not possible, so keep host inside the window
ratio = 0.47
def seek(tx, ty):
    global ratio, STEP, hx, hy
    ok = False
    for it in range(14):
        pos = locate()
        if pos is None: move(5, 5); continue
        ex, ey = tx - pos[0], ty - pos[1]
        if abs(ex) <= 1 and abs(ey) <= 1: ok = True; break
        dx, dy = int(round(ex / ratio)), int(round(ey / ratio))
        # keep the host pointer inside the window; if it would leave, recentre (guest moves too, then re-measure)
        if not (0 <= hx + dx <= 639 and 0 <= hy + dy <= 479) and STEP < 24:
            STEP = 24; ratio = max(ratio, 1.0)    # faster steps -> Mac OS acceleration -> more reach
            dx, dy = int(round(ex / ratio)), int(round(ey / ratio))
        dx = max(-hx, min(639 - hx, dx)); dy = max(-hy, min(479 - hy, dy))   # stay inside the window
        if dx == 0 and dy == 0 and (ex or ey):
            # pinned at a window edge: ratchet -- fast sweep toward the target (Mac OS acceleration moves
            # the guest far), slow return (guest moves little); repeat until free to move again
            sx = 0 if ex == 0 else (1 if ex > 0 else -1); sy = 0 if ey == 0 else (1 if ey > 0 else -1)
            cx, cy = 320 - sx * 200, 240 - sy * 200
            sweep(hx, hy, cx, cy, 2); time.sleep(0.2)
            sweep(cx, cy, 320 + sx * 200, 240 + sy * 200, 24); hx, hy = 320 + sx * 200, 240 + sy * 200
            time.sleep(0.25); continue
        before = pos; move(dx, dy); time.sleep(0.25)
        after = locate()
        if after and (dx or dy):
            moved = abs(after[0] - before[0]) + abs(after[1] - before[1]); asked = abs(dx) + abs(dy)
            if moved: ratio = max(0.15, min(1.5, moved / asked))
    return ok
tx, ty = int(sys.argv[1]), int(sys.argv[2])
if len(sys.argv) > 5: seek(int(sys.argv[4]), int(sys.argv[5]))
ok = seek(tx, ty)
act = sys.argv[3] if len(sys.argv) > 3 else "click"
if act == "click": sh("xdotool", "mousedown", "1"); time.sleep(0.25); sh("xdotool", "mouseup", "1")
elif act == "double":
    for _ in range(2): sh("xdotool", "mousedown", "1"); time.sleep(0.08); sh("xdotool", "mouseup", "1"); time.sleep(0.12)
elif act == "down": sh("xdotool", "mousedown", "1")
elif act == "up": sh("xdotool", "mouseup", "1")
print("ok" if ok else "MISSED", tx, ty, "at", locate())
