#!/usr/bin/env python3
"""menu.py TITLE_X ITEM_Y: choose a menu item on the 7.5.5 reference Mac (press on the title at
(TITLE_X, 10), walk down to ITEM_Y while holding, release)."""
import os, subprocess, sys, time
ENV = dict(os.environ, DISPLAY=":45")
def sh(*a): return subprocess.run(a, env=ENV, capture_output=True, text=True).stdout
here = os.path.dirname(os.path.abspath(__file__))
subprocess.run([sys.executable, os.path.join(here, "macpoint.py"), sys.argv[1], "10", "down"], env=ENV, capture_output=True)
time.sleep(0.8)
src = open(os.path.join(here, "macpoint.py")).read().split("def sweep")[0]
g = {}; exec(src, g); loc = g["locate"]
target = int(sys.argv[2])
for i in range(150):
    p = loc()
    if p and abs(p[1] - target) <= 2: break
    gap = target - (p[1] if p else 0)
    dy = 8 if gap > 20 else (3 if gap > 0 else -2)
    sh("xdotool", "mousemove_relative", "--", "0", str(dy)); time.sleep(0.06)
print("released at", loc())
sh("xdotool", "mouseup", "1")
