#!/usr/bin/env python3
"""
test_elf2pef_cfm_abi.py — Asset-free regression tests for elf2pef.py v3.1 CFM ABI bridging.

Builds tiny synthetic big-endian PPC32 ELF relocatables in memory (no cross-compiler, ROM, or
disk image required) and checks that elf2pef:
  1. leaves SysV function bodies unmodified (no saved-LR `(N+4)(r1)` -> `(N+8)(r1)` rewrite),
  2. points every exported TVect at a 32-byte CFM entry thunk that `bl`s the SysV body,
  3. emits import glue with an Apple-PowerPC-minimum 64-byte frame (LR saved at 56(r1)),
  4. rejects unmapped imports, unsupported relocations, unknown allocated sections, and
     CFM-entry functions that use stack-passed arguments.
"""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools/binary-analysis"))
import elf2pef  # noqa: E402

R_PPC_ADDR16_LO, R_PPC_ADDR16_HA, R_PPC_REL24 = 4, 6, 10
STB_GLOBAL, STT_FUNC = 1, 2

# SysV non-leaf function: stwu; mflr; stw r0,20(r1); bl <import>; lwz r0,20(r1); mtlr; addi; blr
SYSV_NONLEAF = [0x9421FFF0, 0x7C0802A6, 0x90010014, 0x48000001,
                0x80010014, 0x7C0803A6, 0x38210010, 0x4E800020]


def build_elf(text_words, symbols, relocs, extra_sections=(), data_relocs=None):
    """symbols: list of (name, value, size, shndx[, type]) where shndx 1 = .text, 0 = undefined;
    type defaults to STT_FUNC in .text, else STT_NOTYPE (3 = STT_SECTION).
    relocs: list of (offset, symbol_index (1-based into symbols), type).
    data_relocs: (offset, symbol_index, type, addend) entries for a ".rela.data" applying to the
    extra section named ".data"."""
    text = b"".join(struct.pack(">I", w) for w in text_words)
    strtab = bytearray(b"\x00")
    symtab = bytearray(16)  # null symbol
    for sym in symbols:
        name, value, size, shndx = sym[:4]
        stype = sym[4] if len(sym) > 4 else (STT_FUNC if shndx == 1 else 0)
        noff = len(strtab)
        strtab += name.encode() + b"\x00"
        info = ((0 if stype == 3 else STB_GLOBAL) << 4) | stype
        symtab += struct.pack(">IIIBBH", noff, value, size, info, 0, shndx)
    rela = b"".join(struct.pack(">IIi", off, (si << 8) | typ, 0) for off, si, typ in relocs)

    rela_data = b"".join(struct.pack(">IIi", off, (si << 8) | typ, add) for off, si, typ, add in (data_relocs or ()))
    names = [".text", ".rela.text", ".symtab", ".strtab", ".shstrtab"] + [n for n, _ in extra_sections]
    if data_relocs is not None:
        names.append(".rela.data")
    shstr = bytearray(b"\x00")
    name_off = {}
    for n in names:
        name_off[n] = len(shstr)
        shstr += n.encode() + b"\x00"

    body = bytearray(52)  # ELF header placeholder
    layout = {}

    def put(n, blob):
        while len(body) % 4:
            body.append(0)
        layout[n] = (len(body), len(blob))
        body.extend(blob)

    put(".text", text)
    put(".rela.text", rela)
    put(".symtab", bytes(symtab))
    put(".strtab", bytes(strtab))
    put(".shstrtab", bytes(shstr))
    for n, blob in extra_sections:
        put(n, blob)
    if data_relocs is not None:
        put(".rela.data", rela_data)
    while len(body) % 4:
        body.append(0)
    shoff = len(body)

    def sh(n, typ, flags, link=0, info=0, entsize=0):
        off, size = layout[n]
        return struct.pack(">IIIIIIIIII", name_off[n], typ, flags, 0, off, size, link, info, 4, entsize)

    shdrs = bytearray(40)  # null section
    shdrs += sh(".text", 1, 0x6)                       # PROGBITS, ALLOC|EXEC
    shdrs += sh(".rela.text", 4, 0x40, 3, 1, 12)       # RELA -> symtab 3, applies to 1
    shdrs += sh(".symtab", 2, 0, 4, 1, 16)
    shdrs += sh(".strtab", 3, 0)
    shdrs += sh(".shstrtab", 3, 0)
    for n, _ in extra_sections:
        shdrs += sh(n, 1, 0x3 if n == ".data" else 0x2)   # PROGBITS, ALLOC (+WRITE for .data)
    if data_relocs is not None:
        data_idx = 6 + [n for n, _ in extra_sections].index(".data")
        shdrs += sh(".rela.data", 4, 0x40, 3, data_idx, 12)
    body += shdrs
    nsec = 6 + len(extra_sections) + (1 if data_relocs is not None else 0)
    hdr = bytearray(b"\x7fELF\x01\x02\x01" + b"\x00" * 9)
    hdr += struct.pack(">HHIIIIIHHHHHH", 1, 20, 1, 0, 0, shoff, 0, 52, 0, 0, 40, nsec, 5)
    body[:52] = hdr
    return bytes(body)


def run_elf2pef(elf_bytes, imports, exports, entry=None):
    with tempfile.TemporaryDirectory() as td:
        elf = Path(td) / "t.o"
        out = Path(td) / "t.pef"
        elf.write_bytes(elf_bytes)
        res = elf2pef.build_pef(elf, imports, out, exports, entry or {})
        return res, out.read_bytes()


def code_words(pef):
    off, size = struct.unpack(">I", pef[40 + 20:40 + 24])[0], struct.unpack(">I", pef[40 + 16:40 + 20])[0]
    return [struct.unpack(">I", pef[off + i:off + i + 4])[0] for i in range(0, size, 4)]


class Elf2PefCfmAbiTests(unittest.TestCase):
    def nonleaf_elf(self, **kw):
        syms = [("Exported_Fn", 0, 32, 1), ("ImportedFn", 0, 0, 0)]
        return build_elf(SYSV_NONLEAF, syms, [(12, 2, R_PPC_REL24)], **kw)

    def test_body_unmodified_and_tvect_uses_thunk(self):
        res, pef = run_elf2pef(self.nonleaf_elf(), {"ImportedFn": "Kernel"}, ["Exported_Fn"])
        self.assertEqual(res["exports_verified"], 1)
        self.assertEqual(res["cfm_thunks"], 1)
        words = code_words(pef)
        # SysV saved-LR slot (N+4 = 20) is preserved; v3.0 rewrote it to 24 (0x90010018)
        self.assertEqual(words[2], 0x90010014)
        self.assertEqual(words[4], 0x80010014)
        # Import glue follows .text at offset 32: 64-byte frame, LR at 56(r1)
        glue = words[8:22]
        self.assertEqual(glue[1], 0x9421FFC0)
        self.assertEqual(glue[2], 0x90010038)
        self.assertEqual(glue[10], 0x80010038)
        self.assertEqual(glue[11], 0x38210040)
        # bl at .text+12 targets the glue at 32
        self.assertEqual(words[3], 0x48000001 | ((32 - 12) & 0x03FFFFFC))
        # CFM entry thunk follows the 16-byte-aligned glue; its bl targets the body at 0
        thunk_off = 32 + 56 + 8
        thunk = words[thunk_off // 4:thunk_off // 4 + 8]
        self.assertEqual(tuple(thunk[:3]), elf2pef.CFM_THUNK_HEAD)
        self.assertEqual(tuple(thunk[4:]), elf2pef.CFM_THUNK_TAIL)
        self.assertEqual(thunk[3], 0x48000001 | ((0 - (thunk_off + 12)) & 0x03FFFFFC))

    def test_stack_argument_forwarding_stub(self):
        # v3.2: an import declared with 2 extra stack words (e.g. CreateArea, 10 arguments)
        with tempfile.TemporaryDirectory() as td:
            elf, out = Path(td) / "t.o", Path(td) / "t.pef"
            elf.write_bytes(self.nonleaf_elf())
            elf2pef.build_pef(elf, {"ImportedFn": "Kernel"}, out, ["Exported_Fn"], {}, {"ImportedFn": 2})
            words = code_words(out.read_bytes())
        stub = words[8:8 + 3 + 4 + 11]
        self.assertEqual(stub[:3], [0x7C0802A6, 0x9421FFA0, 0x90010058])          # 96-byte frame, LR at 88
        self.assertEqual(stub[3:7], [0x81610068, 0x91610038, 0x8161006C, 0x9161003C])  # SysV SP+8/+12 -> Apple SP+56/+60
        self.assertEqual(stub[-5:], [0x80410014, 0x80010058, 0x38210060, 0x7C0803A6, 0x4E800020])
        with tempfile.TemporaryDirectory() as td:
            elf, out = Path(td) / "t.o", Path(td) / "t.pef"
            elf.write_bytes(self.nonleaf_elf())
            with self.assertRaisesRegex(RuntimeError, "import_stack_words"):
                elf2pef.build_pef(elf, {"ImportedFn": "Kernel"}, out, ["Exported_Fn"], {}, {"ImportedFn": 9})

    def test_toc_relative_data_beyond_32k(self):
        # v3.3: lis r9,big@ha ; lwz r3,big@l(r9) ; blr  with `big` 40000 bytes below the TOC base.
        # v3.2 rewrote HA to "ori r9,r2,0" and could only reach 32 KiB below the TOC.
        sys.path.insert(0, str(REPO / "tools/binary-analysis"))
        import pef_dump  # noqa: E402
        words = [0x3D200000, 0x80690000, 0x4E800020, 0x60000000]
        syms = [("Fn", 0, 16, 1), ("big", 0, 4, 6)]
        elf = build_elf(words, syms, [(2, 2, R_PPC_ADDR16_HA), (6, 2, R_PPC_ADDR16_LO)],
                        extra_sections=[(".data", bytes(40000))])
        res, pef = run_elf2pef(elf, {}, ["Fn"])
        code = code_words(pef)
        self.assertEqual(code[0] >> 16, (15 << 10) | (9 << 5) | 2)          # addis r9,r2,ha
        ha = code[0] & 0xFFFF
        lo = code[1] & 0xFFFF
        delta = ((ha - 0x10000 if ha & 0x8000 else ha) << 16) + (lo - 0x10000 if lo & 0x8000 else lo)
        data = pef_dump.section_image(pef, 1)
        tv = next(e for e in pef_dump.parse_pef(pef)["exports"] if e["name"] == "Fn")["value"]
        toc_base = struct.unpack(">I", data[tv + 4:tv + 8])[0]
        self.assertLess(-toc_base, -32768)                                 # genuinely out of v3.2 range
        self.assertEqual(toc_base + delta, 0)                              # r2 + delta == &big (.data+0)
        self.assertEqual(res["toc_ha"], 1)

    def test_data_import(self):
        # v3.4: lis r9,var@ha ; lwz r3,var+4@l(r9) ; blr  with `var` a data import (e.g.
        # xKernelControlPagingForRange). HA becomes a load of the import's TOC slot (r9 = &var), LO keeps
        # only the addend as displacement, no call glue is emitted, and the import keeps class 2 (TVect),
        # as in D11E4's own PageAllocator.
        words = [0x3D200000, 0x80690000, 0x4E800020, 0x60000000]
        syms = [("Fn", 0, 16, 1), ("var", 0, 0, 0)]
        elf = bytearray(build_elf(words, syms, [(2, 2, R_PPC_ADDR16_HA), (6, 2, R_PPC_ADDR16_LO)]))
        # set the LO relocation's addend to 4 (second rela entry, r_addend field)
        rel_off = elf.find(struct.pack(">II", 6, (2 << 8) | R_PPC_ADDR16_LO))
        struct.pack_into(">i", elf, rel_off + 8, 4)
        with tempfile.TemporaryDirectory() as td:
            elf_p, out = Path(td) / "t.o", Path(td) / "t.pef"
            elf_p.write_bytes(bytes(elf))
            res = elf2pef.build_pef(elf_p, {"var": "MemAllocators"}, out, ["Fn"], {}, {}, {"var"})
            pef = out.read_bytes()
        code = code_words(pef)
        self.assertEqual(code[0], 0x81220000)              # lwz r9,0(r2): import slot 0 at the TOC base
        self.assertEqual(code[1], 0x80690004)              # lwz r3,4(r9)
        self.assertEqual(res["imp_syms"], 1)
        self.assertNotIn(0x4E800421, code[4:])             # no bctrl call glue for the data import
        nsec = struct.unpack(">H", pef[32:34])[0]
        ldr = next(struct.unpack(">I", pef[40 + 28 * i + 20:40 + 28 * i + 24])[0] for i in range(nsec)
                   if pef[40 + 28 * i + 24] == 4)                        # loader section
        nlib, nsym = struct.unpack(">II", pef[ldr + 0x18:ldr + 0x20])
        word = struct.unpack(">I", pef[ldr + 56 + 24 * nlib:ldr + 56 + 24 * nlib + 4])[0]
        self.assertEqual((nsym, word >> 24), (1, 2))                       # one import, class 2 (TVect)

    def _internal_tvect_pef(self, data_sym_index, addend, syms):
        # .text: Exported_Fn (non-leaf) at 0, a 2-word leaf "Task" at 32; .data holds one pointer to Task.
        words = SYSV_NONLEAF + [0x38600000, 0x4E800020]
        elf = build_elf(words, syms, [(12, 2, R_PPC_REL24)], extra_sections=[(".data", b"\x00" * 4)],
                        data_relocs=[(0, data_sym_index, 1, addend)])        # R_PPC_ADDR32
        return run_elf2pef(elf, {"ImportedFn": "Kernel"}, ["Exported_Fn"])

    def _check_internal_tvect(self, res, pef):
        # v3.5: the data word points at a new 8-byte TVect [thunk, TOC] that is not exported; the thunk
        # is new code after the body/glue and ends in a branch to Task (code offset 32).
        nsec = struct.unpack(">H", pef[32:34])[0]
        secs = [struct.unpack(">IIIIIBB", pef[40 + 28 * i + 4:40 + 28 * i + 26]) for i in range(nsec)]
        dsec = next(i for i in range(nsec) if pef[40 + 28 * i + 24] in (1, 2))
        doff, dlen = secs[dsec][4], secs[dsec][3]
        data = pef[doff:doff + dlen] if pef[40 + 28 * dsec + 24] == 1 else None
        self.assertIsNotNone(data, "expected an unpacked data section")
        ptr = struct.unpack(">I", data[0:4])[0]
        thunk_off, _toc = struct.unpack(">II", data[ptr:ptr + 8])
        code = code_words(pef)
        self.assertGreaterEqual(thunk_off, 40)                                # past body and Task
        thunk = code[thunk_off // 4:thunk_off // 4 + 8]
        bl = next(k for k, w in enumerate(thunk) if (w >> 26) == 18 and (w & 3) == 1)
        disp = thunk[bl] & 0x03FFFFFC
        disp -= (disp & 0x02000000) << 1
        self.assertEqual(thunk_off + 4 * bl + disp, 32)                      # the thunk calls Task
        self.assertNotEqual(ptr, 0)
        self.assertEqual(res["exports_verified"], 1)

    def test_function_pointer_in_data_gets_internal_tvect(self):
        syms = [("Exported_Fn", 0, 32, 1), ("ImportedFn", 0, 0, 0), ("Task", 32, 8, 1)]
        self._check_internal_tvect(*self._internal_tvect_pef(3, 0, syms))

    def test_static_function_pointer_via_section_symbol(self):
        # GCC refers to a static function as the .text section symbol + the function's offset.
        syms = [("Exported_Fn", 0, 32, 1), ("ImportedFn", 0, 0, 0), ("Task", 32, 8, 1), ("", 0, 0, 1, 3)]
        self._check_internal_tvect(*self._internal_tvect_pef(4, 32, syms))

    def test_unmapped_import_rejected(self):
        with self.assertRaisesRegex(RuntimeError, "Unmapped undefined symbol"):
            run_elf2pef(self.nonleaf_elf(), {}, ["Exported_Fn"])

    def test_function_address_in_code_rejected(self):
        # lis r3,Fn@ha ; addi r3,r3,Fn@l ; blr  -> ADDR16 against .text needs a TVect
        words = [0x3C600000, 0x38630000, 0x4E800020, 0x60000000]
        elf = build_elf(words, [("Fn", 0, 16, 1)], [(2, 1, R_PPC_ADDR16_HA), (6, 1, R_PPC_ADDR16_LO)])
        with self.assertRaisesRegex(RuntimeError, "Unsupported .text relocation"):
            run_elf2pef(elf, {}, ["Fn"])

    def test_unknown_alloc_section_rejected(self):
        elf = self.nonleaf_elf(extra_sections=[(".rodata.cst8", b"\x00" * 8)])
        with self.assertRaisesRegex(RuntimeError, "Unsupported allocated ELF section"):
            run_elf2pef(elf, {"ImportedFn": "Kernel"}, ["Exported_Fn"])

    def test_stack_passed_arguments_rejected_for_cfm_entry(self):
        # Leaf reading its 9th argument word from the caller's frame: lwz r3,8(r1) ; blr
        elf = build_elf([0x80610008, 0x4E800020], [("NineArgs", 0, 8, 1)], [])
        with self.assertRaisesRegex(RuntimeError, "stack-passed"):
            run_elf2pef(elf, {}, ["NineArgs"])

    def test_entry_point_gets_thunk(self):
        elf = build_elf([0x38600000, 0x4E800020], [("Main", 0, 8, 1)], [])
        res, pef = run_elf2pef(elf, {}, [], {"main": "Main"})
        self.assertEqual(res["cfm_thunks"], 1)


if __name__ == "__main__":
    unittest.main(verbosity=1)
