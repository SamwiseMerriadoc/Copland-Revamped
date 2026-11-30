#!/usr/bin/env python3
"""
pef_dump.py — List imports and exports of Apple PEF (Joy!peff/pwpc) code fragments.

Reads a PEF container from a file, or from a file's data fork inside a classic-HFS Copland
disk image (`--image IMG --path 'Mac OS Folder:System Libraries:Kernel'`), and prints the
imported libraries/symbols and the exported symbols with their class and section. Used to
establish the ground-truth API surface of Copland D11E4 libraries (cf. ADR-0006).

Read-only: never writes to the image.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SYM_CLASS = {0: "code", 1: "data", 2: "tvect", 3: "toc", 4: "glue"}


def parse_pef(data: bytes, base: int = 0) -> dict:
    if data[base : base + 12] != b"Joy!peffpwpc":
        raise ValueError(f"No PEF container (Joy!peffpwpc) at offset {base:#x}")
    sec_count = struct.unpack(">H", data[base + 32 : base + 34])[0]
    secs = [struct.unpack(">iIIIIIBBBB", data[base + 40 + i * 28 : base + 68 + i * 28]) for i in range(sec_count)]
    loader = next((s for s in secs if s[6] == 4), None)
    if loader is None:
        raise ValueError("PEF has no loader section")
    lo = base + loader[5]
    (m_sec, m_off, i_sec, i_off, t_sec, t_off, n_libs, n_imps, n_rel, rel_off, str_off, hash_off,
     hash_pow, n_exp) = struct.unpack(">iIiIiIIIIIIIII", data[lo : lo + 56])
    strs = lo + str_off

    def cstr(off: int) -> str:
        end = data.index(b"\x00", strs + off)
        return data[strs + off : end].decode("mac_roman")

    libs = []
    for i in range(n_libs):
        name_off, old_ver, cur_ver, cnt, first, opts, _, _ = struct.unpack(">IIIIIBBH", data[lo + 56 + i * 24 : lo + 80 + i * 24])
        libs.append({"name": cstr(name_off), "first": first, "count": cnt, "weak": bool(opts & 0x40)})
    imp_base = lo + 56 + n_libs * 24
    imports = []
    for i in range(n_imps):
        w = struct.unpack(">I", data[imp_base + i * 4 : imp_base + i * 4 + 4])[0]
        imports.append({"name": cstr(w & 0xFFFFFF), "class": SYM_CLASS.get((w >> 24) & 0xF, str((w >> 24) & 0xF)),
                        "weak": bool(w & 0x80000000)})
    for lib in libs:
        lib["symbols"] = [s["name"] for s in imports[lib["first"] : lib["first"] + lib["count"]]]

    key_base = lo + hash_off + (1 << hash_pow) * 4
    sym_base = key_base + n_exp * 4
    exports = []
    for i in range(n_exp):
        key = struct.unpack(">I", data[key_base + i * 4 : key_base + i * 4 + 4])[0]
        ca, val, sec = struct.unpack(">IIh", data[sym_base + i * 10 : sym_base + i * 10 + 10])
        nlen = key >> 16
        off = strs + (ca & 0xFFFFFF)
        exports.append({"name": data[off : off + nlen].decode("mac_roman"),
                        "class": SYM_CLASS.get((ca >> 24) & 0xF, str((ca >> 24) & 0xF)), "section": sec, "value": val})
    exports.sort(key=lambda e: e["name"])
    entry = {k: (s, o) for k, s, o in (("main", m_sec, m_off), ("init", i_sec, i_off), ("term", t_sec, t_off)) if s >= 0}
    return {"sections": len(secs), "libraries": libs, "exports": exports, "entry_points": entry}


def unpack_pidata(packed: bytes, total: int) -> bytes:
    """Expand a PEF pattern-initialized data section (sectionKind 2) to its `total` byte image.

    Opcodes (high 3 bits of the first byte; count in the low 5 bits, or a following
    7-bit-per-byte argument when 0): 0 Zero, 1 BlockCopy, 2 RepeatedBlock,
    3 InterleaveRepeatBlockWithBlockCopy, 4 InterleaveRepeatBlockWithZero."""
    out = bytearray()
    i = 0

    def arg() -> int:
        nonlocal i
        v = 0
        while True:
            b = packed[i]; i += 1
            v = (v << 7) | (b & 0x7F)
            if not b & 0x80:
                return v

    while i < len(packed):
        b = packed[i]; i += 1
        op, count = b >> 5, b & 0x1F
        if count == 0:
            count = arg()
        if op == 0:
            out += bytes(count)
        elif op == 1:
            out += packed[i : i + count]; i += count
        elif op == 2:
            rep = arg() + 1
            blk = packed[i : i + count]; i += count
            out += blk * rep
        elif op in (3, 4):
            custom, rep = arg(), arg()
            common = bytes(count) if op == 4 else packed[i : i + count]
            if op == 3:
                i += count
            out += common
            for _ in range(rep):
                out += packed[i : i + custom]; i += custom
                out += common
        else:
            raise ValueError(f"Unknown pidata opcode {op}")
    if len(out) < total:
        out += bytes(total - len(out))
    return bytes(out[:total])


def section_image(data: bytes, index: int, base: int = 0) -> bytes:
    """Return the in-memory image of PEF section `index` (expanding pattern-initialized data)."""
    sec_count = struct.unpack(">H", data[base + 32 : base + 34])[0]
    s = struct.unpack(">iIIIIIBBBB", data[base + 40 + index * 28 : base + 68 + index * 28])
    _, _, total, unpacked, packed, off, kind = s[:7]
    raw = data[base + off : base + off + packed]
    if kind == 2:
        return unpack_pidata(raw, total)
    return raw + bytes(max(0, total - len(raw)))


def import_slots(data: bytes, base: int = 0) -> dict:
    """Run the PEF loader relocation program and return {section-relative data offset: import name}
    for every word that receives an imported symbol (RelocImportRun / RelocSmByImport / RelocLgByImport)."""
    sec_count = struct.unpack(">H", data[base + 32 : base + 34])[0]
    secs = [struct.unpack(">iIIIIIBBBB", data[base + 40 + i * 28 : base + 68 + i * 28]) for i in range(sec_count)]
    lo = base + next(s for s in secs if s[6] == 4)[5]
    (_, _, _, _, _, _, n_libs, n_imps, n_rel, rel_off, str_off, *_rest) = struct.unpack(">iIiIiIIIIIIIII", data[lo : lo + 56])
    strs = lo + str_off
    imp_base = lo + 56 + n_libs * 24
    names = []
    for i in range(n_imps):
        w = struct.unpack(">I", data[imp_base + i * 4 : imp_base + i * 4 + 4])[0]
        end = data.index(b"\x00", strs + (w & 0xFFFFFF))
        names.append(data[strs + (w & 0xFFFFFF) : end].decode("mac_roman"))
    hdr_base = imp_base + n_imps * 4
    slots: dict = {}
    for r in range(n_rel):
        sec_idx, _, count, first = struct.unpack(">HHII", data[hdr_base + r * 12 : hdr_base + r * 12 + 12])
        ops = [struct.unpack(">H", data[lo + rel_off + first + i * 2 : lo + rel_off + first + i * 2 + 2])[0] for i in range(count)]
        st = {"pos": 0, "imp": 0}

        def step(i: int) -> int:
            """Execute the relocation instruction at ops[i]; return the index of the next one."""
            op = ops[i]; i += 1
            if op >> 14 == 0:                               # RelocBySectDWithSkip
                st["pos"] += ((op >> 6) & 0xFF) * 4 + (op & 0x3F) * 4
            elif op >> 13 == 0b010:                         # run group
                sub, run = (op >> 9) & 0xF, (op & 0x1FF) + 1
                if sub == 5:                                # RelocImportRun
                    for _ in range(run):
                        slots[(sec_idx, st["pos"])] = names[st["imp"]]; st["imp"] += 1; st["pos"] += 4
                elif sub == 2:                              # RelocTVector12
                    st["pos"] += 12 * run
                elif sub in (3, 4):                         # RelocTVector8 / RelocVTable8
                    st["pos"] += 8 * run
                else:                                       # RelocBySectC / RelocBySectD
                    st["pos"] += 4 * run
            elif op >> 13 == 0b011:                         # single group
                sub, idx = (op >> 9) & 0xF, op & 0x1FF
                if sub == 0:                                # RelocSmByImport
                    slots[(sec_idx, st["pos"])] = names[idx]; st["imp"] = idx + 1; st["pos"] += 4
                elif sub == 3:                              # RelocSmBySection
                    st["pos"] += 4
                # RelocSmSetSectC / RelocSmSetSectD: no position change
            elif op >> 12 == 0b1000:                        # RelocIncrPosition
                st["pos"] += (op & 0xFFF) + 1
            elif op >> 12 == 0b1001:                        # RelocSmRepeat: blocks = c+1, times = r+1
                repeat(i - 1, ((op >> 8) & 0xF) + 1, (op & 0xFF) + 1)
            elif op >> 10 == 0b101000:                      # RelocSetPosition
                st["pos"] = ((op & 0x3FF) << 16) | ops[i]; i += 1
            elif op >> 10 == 0b101001:                      # RelocLgByImport
                idx = ((op & 0x3FF) << 16) | ops[i]; i += 1
                slots[(sec_idx, st["pos"])] = names[idx]; st["imp"] = idx + 1; st["pos"] += 4
            elif op >> 10 == 0b101100:                      # RelocLgRepeat: blocks = c+1, times = 22-bit count
                repeat(i - 1, ((op >> 6) & 0xF) + 1, ((op & 0x3F) << 16) | ops[i]); i += 1
            elif op >> 10 == 0b101101:                      # RelocLgSetOrBySection
                i += 1
                if ((op >> 6) & 0xF) == 0:
                    st["pos"] += 4
            else:
                raise ValueError(f"Unknown PEF relocation opcode {op:#06x}")
            return i

        def repeat(at: int, blocks: int, times: int) -> None:
            # Replays the preceding `blocks` 16-bit relocation blocks `times` more times.
            for _ in range(times):
                j = at - blocks
                while j < at:
                    j = step(j)

        i = 0
        while i < len(ops):
            i = step(i)
    return slots


def load_from_image(image: Path, hfs_path: str) -> bytes:
    sys.path.insert(0, str(REPO_ROOT / "tools/image-analysis"))
    import b2s_golden_patcher as gp  # noqa: E402

    img = image.read_bytes()
    vol = gp.parse_hfs_volume(img)
    _, files = gp._parse_catalog_raw(gp.read_fork(img, vol, vol.ct_exts, vol.ct_fl_sz))
    f = gp._find_catalog_file(files, ":" + hfs_path.lstrip(":"))
    return bytes(gp.read_fork(img, vol, f.d_exts, f.d_lg_len))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Dump PEF imports/exports")
    ap.add_argument("file", nargs="?", type=Path, help="PEF file on the host")
    ap.add_argument("--image", type=Path, help="Classic-HFS disk image to read from (read-only)")
    ap.add_argument("--path", help="HFS path suffix of the fragment, e.g. 'System Libraries:Kernel'")
    ap.add_argument("--json", action="store_true", help="Emit JSON")
    args = ap.parse_args(argv)
    data = load_from_image(args.image, args.path) if args.image else args.file.read_bytes()
    info = parse_pef(data)
    if args.json:
        print(json.dumps(info, indent=1))
        return 0
    for lib in info["libraries"]:
        print(f"import {lib['name']}{' (weak)' if lib['weak'] else ''}: {', '.join(lib['symbols'])}")
    for e in info["exports"]:
        print(f"export {e['class']:5} sec{e['section']:<2} {e['name']}")
    print(f"# {len(info['exports'])} exports, {sum(l['count'] for l in info['libraries'])} imports, entry {info['entry_points']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
