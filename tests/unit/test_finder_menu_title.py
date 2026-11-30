#!/usr/bin/env python3
"""
test_finder_menu_title.py — Asset-free tests for tools/reverse-engineering/patch_finder_menu_title.py.

Builds a synthetic classic Mac resource fork shaped like the Copland D11E4 Finder's (data at
offset 256, title in fmnu 512 and 518 at payload offset 12 followed directly by the next item,
other resources before and after, a shared-data reference, trailing slack) and checks the
milestone-title rename, the map rebuild, byte-exact round trips, and refusal paths.
"""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools/reverse-engineering"))
import patch_finder_menu_title as pfm  # noqa: E402


def fmnu_title_payload(title: str) -> bytes:
    # 12 bytes of menu header, the even-padded title Pascal string, then the first item ("empt...")
    return bytes.fromhex("01000a000001f90000000000")[:12] + pfm.title_pstring(title) + b"empty item\x80\x00"


def build_fork(resources, slack: int = 40) -> bytes:
    """resources: list of (type4, id, payload_or_shared_id) — a str id means 'share that id's data'."""
    data = bytearray()
    offs = {}
    for rtype, rid, payload in resources:
        if isinstance(payload, str):
            continue
        offs[(rtype, rid)] = len(data)
        data += struct.pack(">I", len(payload)) + payload
    for rtype, rid, payload in resources:
        if isinstance(payload, str):
            offs[(rtype, rid)] = offs[(rtype, int(payload))]

    types = []
    for rtype, rid, _ in resources:
        if rtype not in types:
            types.append(rtype)
    tlist_off = 28
    reflist_base = 2 + 8 * len(types)
    tlist = bytearray(struct.pack(">H", len(types) - 1))
    refs = bytearray()
    for rtype in types:
        ids = [rid for t, rid, _ in resources if t == rtype]
        tlist += rtype + struct.pack(">HH", len(ids) - 1, reflist_base + len(refs))
        for rid in ids:
            refs += struct.pack(">hHI", rid, 0xFFFF, (0x20 << 24) | offs[(rtype, rid)]) + b"\x00" * 4
    doff = 256
    map_body = bytearray(16) + struct.pack(">IHHHH", 0, 0, 0, tlist_off, tlist_off + len(tlist) + len(refs)) + tlist + refs
    moff = doff + len(data)
    header = struct.pack(">IIII", doff, moff, len(data), len(map_body))
    map_body[0:16] = header
    return bytes(header + bytes(240) + data + map_body + bytes(slack))


def resources_of(fork: bytes) -> dict:
    _, _, _, _, data_sec, _, refs = pfm._parse_resource_fork(fork)
    return {(r["type"], r["id"]): data_sec[r["off"] + 4 : r["off"] + 4 + r["size"]] for r in refs}


class FinderMenuTitleTests(unittest.TestCase):
    def fork(self, title="Outer Banks", slack=40):
        return build_fork([
            (b"fmnu", 509, b"\x01\x02" * 30),
            (b"fmnu", 512, fmnu_title_payload(title)),
            (b"STR ", 128, b"\x05hello"),
            (b"fmnu", 518, fmnu_title_payload(title)),
            (b"STR ", 129, "128"),            # shares STR 128's data
            (b"fmnu", 4532, b"\xaa" * 40),
        ], slack=slack)

    def test_pstring_padding(self):
        self.assertEqual(pfm.title_pstring("Piedmont"), b"\x08Piedmont\x00")
        self.assertEqual(pfm.title_pstring("Outer Banks"), b"\x0bOuter Banks")
        self.assertEqual(pfm.title_pstring("Spaz"), b"\x04Spaz\x00")

    def test_rename_rebuilds_map_and_keeps_length(self):
        src = self.fork()
        out, patched = pfm.rename_menu_title(src, "Outer Banks", "Piedmont")
        self.assertEqual(len(out), len(src))
        self.assertEqual(sorted(p["id"] for p in patched), [512, 518])
        self.assertTrue(all(p["new_size"] == p["old_size"] - 2 for p in patched))
        self.assertEqual(pfm.read_finder_title(out), "Piedmont")
        before, after = resources_of(src), resources_of(out)
        self.assertEqual(set(before), set(after))
        for key in before:
            if key[0] == b"fmnu" and key[1] in (512, 518):
                self.assertEqual(after[key], before[key].replace(b"\x0bOuter Banks", b"\x08Piedmont\x00"))
                self.assertTrue(after[key].endswith(b"empty item\x80\x00"))
            else:
                self.assertEqual(after[key], before[key], key)
        doff, moff, dlen, mlen = struct.unpack(">IIII", out[:16])
        self.assertEqual(out[moff : moff + 16], out[:16])          # map header copy matches
        self.assertEqual(moff, doff + dlen)

    def test_round_trip_is_byte_exact(self):
        src = self.fork()
        mid, _ = pfm.rename_menu_title(src, "Outer Banks", "Piedmont")
        back, _ = pfm.rename_menu_title(mid, "Piedmont", "Outer Banks")
        self.assertEqual(back, src)

    def test_refusals(self):
        src = self.fork(slack=0)
        with self.assertRaises(ValueError):                         # no room to grow
            pfm.rename_menu_title(src, "Outer Banks", "A Much Longer Milestone Codename")
        with self.assertRaises(ValueError):                         # title not present
            pfm.rename_menu_title(self.fork(), "Tidewater", "Piedmont")

    def test_cli_rule15_guard(self):
        with tempfile.TemporaryDirectory() as td:
            img = Path(td) / "x.img"
            img.write_bytes(b"\x00" * 4096)
            with self.assertRaises(SystemExit):
                pfm.main(["--src", str(img)])
            with self.assertRaises(SystemExit):
                pfm.main(["--src", str(img), "--out", str(img)])
            self.assertEqual(img.read_bytes(), b"\x00" * 4096)


if __name__ == "__main__":
    unittest.main(verbosity=1)
