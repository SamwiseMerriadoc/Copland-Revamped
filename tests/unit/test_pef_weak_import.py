#!/usr/bin/env python3
"""Asset-free tests for the F-24 helpers in tools/image-analysis/b2s_golden_patcher.py:
pef_add_weak_import_library() and library_cfrg() (R1), pef_append_import() and _obit_region_code() (F-24f)."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/image-analysis"))
import b2s_golden_patcher as gp  # noqa: E402


def _synthetic_pef() -> bytes:
    """Container + one code section + loader section with one import library ("Kernel", 1 symbol)."""
    strings = b"Kernel\0ExitTask\0\0"                      # padded to a multiple of 4 (16 bytes)
    libs = struct.pack(">IIIIIBBH", 0, 0, 0, 1, 0, 0, 0, 0)
    syms = struct.pack(">I", (2 << 24) | 7)               # class 2 (TVector), name offset 7
    reloc_hdr = struct.pack(">HHII", 1, 0, 1, 0)
    relocs = struct.pack(">H", 0x4000) + b"\0\0"
    hash_tbl = struct.pack(">I", 0)
    body = libs + syms + reloc_hdr
    reloc_off = 56 + len(body)
    str_off = reloc_off + len(relocs)
    hash_off = str_off + len(strings)
    hdr = struct.pack(">iIiIiIIIIIIIII", -1, 0, -1, 0, -1, 0, 1, 1, 1, reloc_off, str_off, hash_off, 0, 0)
    loader = hdr + body + relocs + strings + hash_tbl
    code = b"\x4e\x80\x00\x20" * 4
    cont = bytearray(b"Joy!peffpwpc" + struct.pack(">IIIII", 1, 0, 0, 0, 0) + struct.pack(">HHI", 2, 1, 0))
    code_off = 40 + 2 * 28
    ld_off = code_off + len(code)
    cont += struct.pack(">iIIIIIBBBB", -1, 0, len(code), len(code), len(code), code_off, 0, 1, 4, 0)
    cont += struct.pack(">iIIIIIBBBB", -1, 0, len(loader), len(loader), len(loader), ld_off, 4, 1, 4, 0)
    return bytes(cont) + code + loader


def _loader(pef: bytes) -> tuple[bytes, tuple]:
    h = pef[40 + 28 : 40 + 56]
    size, off = struct.unpack(">I", h[16:20])[0], struct.unpack(">I", h[20:24])[0]
    ld = pef[off : off + size]
    return ld, struct.unpack(">iIiIiIIIIIIIII", ld[:56])


def _synthetic_pef_with_data() -> bytes:
    """Code + data (kind 1, 0x20 bytes, one relocation RelocSmByImport 0) + loader with one library
    ("AppleEventsPreemptive", 1 symbol); the data relocation block ends where the strings start."""
    strings = b"AppleEventsPreemptive\0AESendEvent\0"
    libs = struct.pack(">IIIIIBBH", 0, 0, 0, 1, 0, 0, 0, 0)
    syms = struct.pack(">I", (2 << 24) | 22)
    reloc_hdr = struct.pack(">HHII", 1, 0, 1, 0)
    relocs = struct.pack(">H", 0x6000)
    body = libs + syms + reloc_hdr
    reloc_off = 56 + len(body)
    str_off = reloc_off + len(relocs)
    hash_off = (str_off + len(strings) + 3) & ~3
    strings += b"\0" * (hash_off - str_off - len(strings))
    hdr = struct.pack(">iIiIiIIIIIIIII", 1, 0, -1, 0, -1, 0, 1, 1, 1, reloc_off, str_off, hash_off, 0, 0)
    loader = hdr + body + relocs + strings + struct.pack(">I", 0)
    code, data = b"\x4e\x80\x00\x20" * 4, bytes(0x20)
    cont = bytearray(b"Joy!peffpwpc" + struct.pack(">IIIII", 1, 0, 0, 0, 0) + struct.pack(">HHI", 3, 2, 0))
    code_off = 40 + 3 * 28
    data_off = code_off + len(code)
    ld_off = data_off + len(data)
    cont += struct.pack(">iIIIIIBBBB", -1, 0, len(code), len(code), len(code), code_off, 0, 1, 4, 0)
    cont += struct.pack(">iIIIIIBBBB", -1, 0, len(data), len(data), len(data), data_off, 1, 1, 4, 0)
    cont += struct.pack(">iIIIIIBBBB", -1, 0, len(loader), len(loader), len(loader), ld_off, 4, 1, 4, 0)
    return bytes(cont) + code + data + loader


class AppendImportTests(unittest.TestCase):
    def test_appends_library_symbol_slot_and_relocations(self) -> None:
        old = _synthetic_pef_with_data()
        new, slot, di = gp.pef_append_import(old, "AppleEventsPreemptive", "AEPutAttributePtr")
        self.assertEqual((slot, di), (0x20, 1))
        self.assertEqual(struct.unpack(">I", new[40 + 28 + 8 : 40 + 28 + 12])[0], 0x24)   # data totalSize + 4
        body = 40 + 3 * 28
        self.assertEqual(new[body : body + 16 + 0x20], old[body : body + 16 + 0x20])   # code + data bytes unchanged
        lh = new[40 + 56 : 40 + 84]
        size, off = struct.unpack(">I", lh[16:20])[0], struct.unpack(">I", lh[20:24])[0]
        self.assertEqual(off + size, len(new))
        ld = new[off : off + size]
        h = struct.unpack(">iIiIiIIIIIIIII", ld[:56])
        self.assertEqual((h[6], h[7], h[8]), (2, 2, 1))
        self.assertEqual(h[11] % 4, 0)                                   # hash table stays aligned
        name_off, _, _, nsym, first, opts, _, _ = struct.unpack(">IIIIIBBH", ld[80:104])
        self.assertEqual((nsym, first, opts), (1, 1, 0))
        self.assertEqual(ld[h[10] + name_off : ld.index(0, h[10] + name_off)], b"AppleEventsPreemptive")
        sym = struct.unpack(">I", ld[56 + 48 + 4 : 56 + 48 + 8])[0]
        self.assertEqual(sym >> 24, 2)
        self.assertEqual(ld[h[10] + (sym & 0xFFFFFF) : ld.index(0, h[10] + (sym & 0xFFFFFF))], b"AEPutAttributePtr")
        rh = struct.unpack(">HHII", ld[56 + 48 + 8 : 56 + 48 + 20])
        self.assertEqual(rh[2], 4)
        instrs = struct.unpack(">4H", ld[h[9] : h[9] + 8])
        self.assertEqual(instrs, (0x6000, 0xA000, 0x0020, 0x6001))      # old reloc + SetPosition(0x20) + SmByImport(1)
        self.assertEqual(ld[h[11] :], struct.pack(">I", 0))

    def test_obit_region_code(self) -> None:
        code = gp._obit_region_code(0x631C, 0x3B94)
        self.assertEqual(len(code), 63 * 4)
        words = [struct.unpack(">I", code[i : i + 4])[0] for i in range(0, len(code), 4)]
        self.assertIn(0x81823B94, words)                                 # lwz r12,0x3b94(r2): new TOC slot
        self.assertIn(0x3C00616C, words)                                 # lis r0,'al' ('alwi')
        self.assertEqual(words[-1], 0x60000000)
        self.assertEqual(words[0], 0x90610040)                           # region starts like the original


class CanonicalVectorsPefTests(unittest.TestCase):
    def test_tracked_pef_is_canonical(self) -> None:
        import hashlib

        data = gp.CANONICAL_68K_VECTORS_PEF.read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), gp.CANONICAL_68K_VECTORS_SHA256)
        self.assertEqual(data[:12], b"Joy!peffpwpc")


class WeakImportTests(unittest.TestCase):
    def test_adds_weak_library_without_symbols(self) -> None:
        old = _synthetic_pef()
        new = gp.pef_add_weak_import_library(old, "68kExceptionVectors")
        ld, hdr = _loader(new)
        _, old_hdr = _loader(old)
        self.assertEqual(hdr[6], 2)                        # importedLibraryCount
        self.assertEqual(hdr[7], 1)                        # totalImportedSymbolCount unchanged
        self.assertEqual(hdr[9], old_hdr[9] + 24)          # relocInstrOffset
        self.assertEqual(hdr[10], old_hdr[10] + 24)        # loaderStringsOffset
        name_off, _, _, nsym, first, opts, _, _ = struct.unpack(">IIIIIBBH", ld[80:104])
        self.assertEqual((nsym, first, opts), (0, 1, 0x40))
        name = ld[hdr[10] + name_off : ld.index(0, hdr[10] + name_off)]
        self.assertEqual(name, b"68kExceptionVectors")
        self.assertEqual(ld[hdr[10] : hdr[10] + 6], b"Kernel")   # existing names keep their offsets
        self.assertEqual(len(new) - len(old), 24 + 20)
        self.assertEqual(struct.unpack(">I", new[40 + 28 + 8 : 40 + 28 + 12])[0], len(ld))

    def test_refuses_duplicate(self) -> None:
        once = gp.pef_add_weak_import_library(_synthetic_pef(), "X")
        with self.assertRaises(ValueError):
            gp.pef_add_weak_import_library(once, "X")

    def test_library_cfrg_clone(self) -> None:
        tmpl = bytes(28) + struct.pack(">I", 1) + b"pwpc" + bytes(36) + struct.pack(">H", 0x3C) + b"\x0e68kEnvironment" + bytes(3)
        out = gp.library_cfrg(tmpl, "68kExceptionVectors")
        self.assertEqual(out[:36], tmpl[:36])
        size = struct.unpack(">H", out[72:74])[0]
        self.assertEqual(size, 64)                         # 42 + 1 + 19 = 62 -> 64
        self.assertEqual(out[74], 19)
        self.assertEqual(out[75:94], b"68kExceptionVectors")
        self.assertEqual(len(out), 32 + size)


if __name__ == "__main__":
    unittest.main(verbosity=2)
