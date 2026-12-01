#!/usr/bin/env python3
"""List function names recovered from PowerPC traceback tables in a PEF code section.

MPW/MrC-built D11E4 fragments keep a traceback table after each function; its name field
recovers internal (non-exported) function names that Ghidra's PEF loader does not see.
Prints TSV: code_offset  tbtable_offset  name   (offsets are relative to the code section).

  python3 tb_names.py build/ghidra/bin/System_Libraries__Windows__Windows.pef [--json out.json]
"""
import argparse
import json
import struct
import sys
from pathlib import Path


def code_section(b: bytes) -> tuple[dict, bytes]:
    if not b.startswith(b"Joy!peff"):
        raise SystemExit("not a PEF container")
    nsec = struct.unpack(">H", b[32:34])[0]
    for i in range(nsec):
        h = b[40 + 28 * i:68 + 28 * i]
        _name, addr, tot, _unp, clen, coff = struct.unpack(">iIIIII", h[:24])
        if h[24] == 0:  # kind 0 = code
            return dict(index=i, default_addr=addr, total=tot, len=clen, offset=coff), b[coff:coff + clen]
    raise SystemExit("no code section")


def scan(c: bytes) -> list[tuple[int, int, str]]:
    funcs, i = [], 0
    while i < len(c) - 12:
        if c[i:i + 4] == b"\0\0\0\0":
            v, lang, f1, f2 = c[i + 4], c[i + 5], c[i + 6], c[i + 7]
            if v == 0 and lang < 16 and (f2 & 0x40) and (f1 & 0x20):  # name_present, has_tboff
                p = i + 12
                if c[i + 10] or (c[i + 11] >> 1):  # fixed/float parms -> parminfo word
                    p += 4
                if p + 4 > len(c):
                    i += 4
                    continue
                tboff = struct.unpack(">I", c[p:p + 4])[0]
                p += 4
                if f2 & 0x80:  # int_hndl
                    p += 4
                if f1 & 0x08 and p + 4 <= len(c):  # has_ctl
                    n = struct.unpack(">I", c[p:p + 4])[0]
                    p += 4 + 4 * n
                if p + 2 > len(c):  # false positive near the end of the section
                    i += 4
                    continue
                nl = struct.unpack(">H", c[p:p + 2])[0]
                if 0 < nl < 300:
                    nm = c[p + 2:p + 2 + nl].decode("latin-1")
                    if nm.isprintable() and tboff <= i:
                        funcs.append((i - tboff, i, nm))
                        i = (p + 2 + nl + 3) & ~3
                        continue
        i += 4
    return funcs


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("pef", type=Path)
    ap.add_argument("--json", type=Path, help="also write {code, funcs} JSON")
    a = ap.parse_args()
    sec, c = code_section(a.pef.read_bytes())
    funcs = scan(c)
    print(f"# code section {sec['index']}: file+0x{sec['offset']:x}, {sec['len']} B; {len(funcs)} named functions",
          file=sys.stderr)
    for start, tb, name in funcs:
        print(f"0x{start:06x}\t0x{tb:06x}\t{name}")
    if a.json:
        a.json.write_text(json.dumps(dict(code=sec, funcs=funcs)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
