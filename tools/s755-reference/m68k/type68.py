#!/usr/bin/env python3
"""type68.py TEXT: type ASCII text into the 68K reference via QEMU sendkey."""
import sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from qmon import hmp
SHIFTED = {'!':'1','@':'2','#':'3','$':'4','%':'5','^':'6','&':'7','*':'8','(':'9',')':'0','_':'minus','+':'equal',
           '{':'bracket_left','}':'bracket_right',':':'semicolon','"':'apostrophe','<':'comma','>':'dot','?':'slash','|':'backslash','~':'grave_accent'}
PLAIN = {' ':'spc','-':'minus','=':'equal','[':'bracket_left',']':'bracket_right',';':'semicolon',"'":'apostrophe',
         ',':'comma','.':'dot','/':'slash','\\':'backslash','`':'grave_accent'}
cmds = []
for ch in sys.argv[1]:
    if ch.isalpha(): cmds.append(f"sendkey {'shift-' if ch.isupper() else ''}{ch.lower()}")
    elif ch.isdigit(): cmds.append(f"sendkey {ch}")
    elif ch in PLAIN: cmds.append(f"sendkey {PLAIN[ch]}")
    elif ch in SHIFTED: cmds.append(f"sendkey shift-{SHIFTED[ch]}")
    else: raise SystemExit(f"cannot type {ch!r}")
hmp(*cmds, delay=0.15)
