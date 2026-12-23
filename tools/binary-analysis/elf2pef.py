#!/usr/bin/env python3
"""
elf2pef.py v3.6 — Copland D11E4 PowerPC ELF32 -> Apple PEF (Joy!peff / pwpc) Packager
(originated in Alpha Milestone A1 as v2.1; v3.0 added the CFM trampoline in Beta B1; v3.1 replaced
the SysV saved-LR rewriter with CFM entry thunks and made unmapped imports / unknown relocations errors;
v3.2 forwards argument words 9..16 for imports declared in the manifest's "import_stack_words";
v3.3 addresses data TOC-relatively with full @ha/@l arithmetic, lifting the 32 KiB data limit;
v3.4 supports data imports (manifest "data_imports"; see the relocation pass);
v3.5 gives function pointers in data internal TVects (see the R_PPC_ADDR32 pass);
v3.6 relocates internal TVects that do not follow the exported ones, and checks the emitted
relocations against the ELF input before writing (check_relocations))
Converts a big-endian PowerPC 32-bit ELF relocatable object (.o) + import map into a
spec-compliant Apple PEF container with:
  - sec 0 (Code): PowerPC .text (unmodified SysV bodies) + CFM cross-TOC import glue stubs
                  + 32-byte CFM entry thunks (one per exported / entry-point TVect)
  - sec 1 (Data): .rodata + .data + TOC (4-byte import pointer slots + 8-byte TVects)
  - sec 2 (Loader): PEFLoaderInfoHeader, imported libs/syms, PEF relocations
                    (RelocImportRun, RelocBySectC/RelocBySectD for TVects, and
                     RelocBySectD for R_PPC_ADDR32 data-section TVect/data pointers),
                    string table, and exact Apple PEFComputeHashWord export hash table.
"""
import struct, sys, json, time
from pathlib import Path

# Exact Apple Inside Macintosh / CFM PEF export hash function
def pef_compute_hash_word(name: bytes) -> int:
    # Exact Apple Inside Macintosh PEFComputeHashWord (signed int32_t right shift!)
    hash_val = 0
    for b in name:
        s_hv = hash_val - 0x100000000 if (hash_val & 0x80000000) else hash_val
        hash_val = ((hash_val << 1) - (s_hv >> 16)) & 0xFFFFFFFF
        hash_val = (hash_val ^ b) & 0xFFFFFFFF
    s_hv = hash_val - 0x100000000 if (hash_val & 0x80000000) else hash_val
    return (len(name) << 16) | ((hash_val ^ (s_hv >> 16)) & 0xFFFF)

def pef_hash_index(hash_word: int, table_power: int) -> int:
    mask = (1 << table_power) - 1
    return ((hash_word ^ (hash_word >> table_power)) & mask)

def parse_elf32_be(data: bytes):
    assert data[:4] == b"\x7fELF" and data[4] == 1 and data[5] == 2, "Expected 32-bit big-endian ELF"
    e_shoff = struct.unpack(">I", data[32:36])[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack(">HHH", data[46:52])

    shdrs = []
    for i in range(e_shnum):
        o = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize = \
            struct.unpack(">IIIIIIIIII", data[o:o+40])
        shdrs.append({
            "idx": i, "name_off": sh_name, "type": sh_type, "flags": sh_flags,
            "offset": sh_offset, "size": sh_size, "link": sh_link, "info": sh_info,
            "align": sh_addralign, "entsize": sh_entsize,
            "bytes": data[sh_offset:sh_offset+sh_size] if sh_type != 8 else b"\x00" * sh_size
        })
    shstr = shdrs[e_shstrndx]["bytes"]
    for s in shdrs:
        end = shstr.index(b"\x00", s["name_off"])
        s["name"] = shstr[s["name_off"]:end].decode("ascii", errors="replace")

    by_name = {s["name"]: s for s in shdrs}
    symtab_sec = by_name[".symtab"]
    strtab = shdrs[symtab_sec["link"]]["bytes"]
    syms = []
    for i in range(0, symtab_sec["size"], 16):
        st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack(">IIIBBH", symtab_sec["bytes"][i:i+16])
        end = strtab.index(b"\x00", st_name)
        sname = strtab[st_name:end].decode("ascii", errors="replace")
        syms.append({
            "idx": i // 16, "name": sname, "value": st_value, "size": st_size,
            "bind": st_info >> 4, "type": st_info & 0xF, "shndx": st_shndx
        })

    relas = {}
    for s in shdrs:
        if s["type"] == 4: # SHT_RELA
            target = shdrs[s["info"]]["name"]
            lst = []
            for i in range(0, s["size"], 12):
                r_offset, r_info, r_addend = struct.unpack(">IIi", s["bytes"][i:i+12])
                lst.append({"offset": r_offset, "sym": r_info >> 8, "type": r_info & 0xFF, "addend": r_addend})
            relas[target] = lst

    return shdrs, by_name, syms, relas

SEC1_NAMES = (".rodata", ".rodata.str1.4", ".rodata.str1.1", ".data", ".bss")

# CFM entry thunk (32 B) emitted for every TVect (exports and main/init/term). A CFM caller
# (Apple PowerPC ABI) reaches the SysV body through it:
#   mflr r0 ; stw r0,8(r1)      -> CFM callee saves LR in the caller's linkage area (caller_SP+8)
#   stwu r1,-64(r1)             -> 64-byte frame (24 B linkage + 32 B parameter area + 8 B pad), so
#                                  the SysV body's own LR save at its caller_SP+4 lands in this frame
#   bl body                     -> unmodified SysV function
#   addi r1,r1,64 ; lwz r0,8(r1) ; mtlr r0 ; blr
# Limits: register-only arguments (<= 8 words, no 64-bit scalars, which SysV and Apple PowerPC
# assign to different GPRs) and no varargs; stack-passed parameters are rejected at build time.
CFM_THUNK_HEAD = (0x7C0802A6, 0x90010008, 0x9421FFC0)
CFM_THUNK_TAIL = (0x38210040, 0x80010008, 0x7C0803A6, 0x4E800020)

def align16(buf: bytearray):
    rem = len(buf) % 16
    if rem:
        buf.extend(b"\x00" * (16 - rem))

def check_register_only_args(code: bytearray, fstart: int, fsize: int, fname: str) -> None:
    """Reject a CFM-entry function whose SysV body reads or writes its caller's frame above the
    linkage words, i.e. uses stack-passed parameters or a va_list overflow area. A CFM caller
    places those at caller_SP+24.. (Apple PowerPC), but SysV code expects them at caller_SP+8..,
    so the entry thunk cannot bridge them."""
    frame = 0
    for off in range(fstart, fstart + fsize, 4):
        w = struct.unpack(">I", code[off:off+4])[0]
        if (w & 0xFFFF0000) == 0x94210000:                 # stwu r1,-N(r1)
            frame = 0x10000 - (w & 0xFFFF)
            break
        if (w & 0xFC1FFFFF) == 0x7C01016E:                 # stwux rS,r1,rB (dynamic frame)
            raise RuntimeError(f"{fname}: dynamic stack frame (stwux) is not supported for CFM entry")
    for off in range(fstart, fstart + fsize, 4):
        w = struct.unpack(">I", code[off:off+4])[0]
        op, ra = w >> 26, (w >> 16) & 0x1F
        disp = w & 0xFFFF
        disp = disp - 0x10000 if disp & 0x8000 else disp
        if ra == 1 and (op == 14 or 32 <= op <= 47) and disp >= frame + 8:
            raise RuntimeError(f"{fname}: accesses caller frame at {disp}(r1) (frame {frame}): stack-passed "
                               f"arguments/varargs cannot be bridged by the CFM entry thunk")


def check_relocations(shdrs, syms, sec1_map, sec1, code, reloc_ops, imp_slots, tvect_offsets):
    """Decode the emitted relocation instructions and hold them against the ELF input: every import
    slot, both words of every TVect and every R_PPC_ADDR32 of a data section must be relocated with
    the right section base, nothing else may be, and a function pointer must reach the TVect of the
    function the ELF names."""
    def fail(msg):
        raise RuntimeError(f"relocation self-check: {msg}")

    def word(buf, off):
        return struct.unpack(">I", buf[off:off+4])[0]

    kind = {}                # data offset -> 'C'ode, 'D'ata or 'I'mport
    ops = iter(struct.unpack(f">{len(reloc_ops) // 2}H", bytes(reloc_ops)))
    pos = 0
    for op in ops:
        if op & 0xFC00 == 0xA000:                          # RelocSetPosition
            pos = ((op & 0x3FF) << 16) | next(ops)
            continue
        k = {0x4000: "C", 0x4200: "D", 0x4A00: "I"}.get(op & 0xFE00)
        if k is None:
            fail(f"unexpected instruction {op:#06x}")
        for _ in range((op & 0x1FF) + 1):
            if pos + 4 > len(sec1) or pos in kind:
                fail(f"data+{pos:#x} is relocated twice or lies outside the section")
            kind[pos] = k
            pos += 4
    for slot in imp_slots:
        if kind.get(slot) != "I":
            fail(f"import slot at data+{slot:#x} is not relocated")
    for tv in tvect_offsets:
        if kind.get(tv) != "C" or kind.get(tv + 4) != "D":
            fail(f"transition vector at data+{tv:#x} is not relocated")
    want = len(imp_slots) + 2 * len(tvect_offsets)
    text_idx = next(s["idx"] for s in reversed(shdrs) if s["name"] == ".text")
    for s in shdrs:              # the ELF's own tables, not the grouping used to build
        if s["type"] not in (4, 9) or s["info"] >= len(shdrs):
            continue
        t = shdrs[s["info"]]
        if not t["flags"] & 0x2 or t["name"] == ".eh_frame":
            continue
        if s["type"] != 4:
            fail(f"{s['name']}: SHT_REL relocations are not supported")
        if t["name"] == ".text":  # resolved in the code, no loader relocation
            if t["idx"] != text_idx:
                fail(f"{s['name']} belongs to a .text section that is not laid out")
            continue
        if s["size"] >= 12 and t["idx"] not in sec1_map:
            fail(f"{s['name']} belongs to a {t['name']} section that is not laid out")
        for i in range(0, s["size"] - 11, 12):
            off, info, addend = struct.unpack(">IIi", s["bytes"][i:i+12])
            sym = syms[info >> 8]
            at = sec1_map[t["idx"]] + off
            want += 1
            if kind.get(at) != "D":
                fail(f"{t['name']}+{off:#x} ({sym['name']}) is not relocated")
            v = word(sec1, at)
            if sym["shndx"] == text_idx:
                if kind.get(v) != "C":
                    fail(f"{t['name']}+{off:#x} does not point at a transition vector")
                thunk = word(sec1, v)
                fofs = sym["value"] + addend
                if (word(code, thunk + 12) - 0x48000001) & 0x03FFFFFC != (fofs - (thunk + 12)) & 0x03FFFFFC:
                    fail(f"{t['name']}+{off:#x} points at the transition vector of another function than "
                         f".text+{fofs:#x} (two functions with one name?)")
            elif sym["shndx"] not in sec1_map or v != (sec1_map[sym["shndx"]] + sym["value"] + addend) & 0xFFFFFFFF:
                fail(f"{t['name']}+{off:#x} does not point at {sym['name']!r}")
    if len(kind) != want:
        fail(f"{len(kind)} words relocated, {want} expected")


def build_pef(elf_path: Path, lib_import_map: dict, out_pef: Path, export_list: list, entry_syms: dict | None = None,
              import_stack_words: dict | None = None, data_imports: set | None = None):
    raw = elf_path.read_bytes()
    shdrs, by_name, syms, relas = parse_elf32_be(raw)

    # 1. Assemble sec 0 (code = .text) and sec 1 (data = .rodata + .data + TOC)
    code = bytearray(by_name.get(".text", {"bytes": b""})["bytes"])
    align16(code)

    # v3.1 (2026-11-29): SysV function bodies are no longer rewritten. Up to v3.0, every non-leaf
    # function's `stw/lwz r0,(N+4)(r1)` was moved to `(N+8)(r1)` (the Apple CFM saved-LR slot).
    # For intra-module SysV -> SysV calls, `caller_SP+8` is the *caller's* first local word, so the
    # rewrite overwrote live locals with the return address (e.g. PageAllocator_NewFixed reloads
    # the inlined Grow() areaID from 8(r1) after `bl SerialLog`). CFM compatibility is now provided
    # at the module boundary instead: every TVect points at a CFM entry thunk (see below) that
    # saves LR at the CFM slot `caller_SP+8` and gives the SysV body a frame of its own.

    # Every allocated section with content must be one elf2pef knows how to lay out; anything
    # else (e.g. .text.unlikely, .rodata.cst8, .sdata) would otherwise be silently dropped.
    known_alloc = {".text", ".eh_frame"} | set(SEC1_NAMES)
    unknown_alloc = sorted(s["name"] for s in shdrs if (s["flags"] & 0x2) and s["size"] > 0
                           and s["name"] not in known_alloc)
    if unknown_alloc:
        raise RuntimeError(f"Unsupported allocated ELF section(s) {unknown_alloc}; elf2pef only lays out "
                           f".text and {list(SEC1_NAMES)}")

    sec1 = bytearray()
    sec1_map = {}
    sec1_names = SEC1_NAMES
    for sname in sec1_names:
        if sname in by_name and by_name[sname]["size"] > 0:
            align16(sec1)
            sec1_map[by_name[sname]["idx"]] = len(sec1)
            sec1.extend(by_name[sname]["bytes"])
    align16(sec1)

    # Identify all undefined external symbols referenced by relocations
    used_undef = []
    seen_u = set()
    for rlist in relas.values():
        for r in rlist:
            sym = syms[r["sym"]]
            if sym["shndx"] == 0 and sym["name"] and sym["name"] not in seen_u:
                seen_u.add(sym["name"])
                used_undef.append(sym["name"])

    # Group undefined symbols by imported CFM library. Every undefined symbol must be mapped
    # explicitly in the manifest's "imports": up to v3.0 unmapped names silently defaulted to
    # "Kernel", which hid compiler-generated runtime calls (__umoddi3, memcpy) that the real
    # Copland "Kernel" library does not export (see ADR-0006 ground-truth import tables).
    unmapped = [u for u in used_undef if u not in lib_import_map]
    if unmapped:
        raise RuntimeError(f"Unmapped undefined symbol(s) {unmapped}: add each to the manifest \"imports\" "
                           f"with its D11E4 CFM library, or remove the reference from the source")
    imp_by_lib = {}
    for uname in used_undef:
        lib = lib_import_map[uname]
        imp_by_lib.setdefault(lib, []).append(uname)

    # Flat ordered imported symbol list
    imp_libs_ordered = []
    imp_syms_ordered = []
    imp_sym_index = {}
    for lib, slist in sorted(imp_by_lib.items()):
        first_idx = len(imp_syms_ordered)
        for sn in slist:
            imp_sym_index[sn] = len(imp_syms_ordered)
            imp_syms_ordered.append((lib, sn))
        imp_libs_ordered.append((lib, first_idx, len(slist)))

    # Reserve TOC in sec 1:
    #   - Import TVect pointer slots (4 B each) at toc_base
    #   - Exported Transition Vectors (8 B each: [code_off, toc_base]) right after
    toc_base = len(sec1)
    imp_toc_slot = {}
    for _, sn in imp_syms_ordered:
        imp_toc_slot[sn] = len(sec1)
        sec1.extend(b"\x00\x00\x00\x00")

    # Generate CFM cross-TOC import glue stubs in sec 0 for every imported function
    imp_glue_off = {}
    import_stack_words = import_stack_words or {}
    data_imports = set(data_imports or ())
    for name, words in import_stack_words.items():
        if not (isinstance(words, int) and 1 <= words <= 8):
            raise RuntimeError(f"import_stack_words[{name!r}] must be 1..8, got {words!r}")
    for _, sn in imp_syms_ordered:
        if sn in data_imports:
            continue                     # data import: no call glue; code reads its address from the TOC slot
        disp = imp_toc_slot[sn] - toc_base
        imp_glue_off[sn] = len(code)
        k = import_stack_words.get(sn, 0)
        if k:
            # v3.2 stack-argument-forwarding stub for imports with more than 8 argument words
            # (e.g. D11E4 CreateArea: 10, CreateTask: 9). SysV places argument words 9.. at the
            # caller's SP+8..; Apple PowerPC expects them in the caller's parameter area at
            # SP+56.. . 96-byte frame: linkage 0..23, parameter area 24..87 (16 words), LR at 88.
            words = [0x7C0802A6, 0x9421FFA0, 0x90010058]              # mflr r0; stwu r1,-96(r1); stw r0,88(r1)
            for i in range(k):
                words += [0x81610000 | (96 + 8 + 4 * i),               # lwz r11, (96+8+4i)(r1)  (caller's SysV word 9+i)
                          0x91610000 | (56 + 4 * i)]                   # stw r11, (56+4i)(r1)    (Apple parameter word 9+i)
            words += [0x81820000 | (disp & 0xFFFF), 0x90410014,        # lwz r12,disp(r2); stw r2,20(r1)
                      0x800C0000, 0x804C0004, 0x7C0903A6, 0x4E800421, # lwz r0,0(r12); lwz r2,4(r12); mtctr r0; bctrl
                      0x80410014, 0x80010058, 0x38210060,             # lwz r2,20(r1); lwz r0,88(r1); addi r1,r1,96
                      0x7C0803A6, 0x4E800020]                         # mtlr r0; blr
            code.extend(struct.pack(">" + "I" * len(words), *words))
            continue
        # Self-Restoring CFM Trampoline Stub (56 bytes, v3.1 64-byte frame):
        # Allocates an Apple-PowerPC-minimum 64-byte frame (24 B linkage area + 32 B parameter
        # area + 8 B private), saves caller LR at private 56(r1), saves caller TOC r2 at the CFM
        # TOC slot 20(r1), calls callee via bctrl, restores r2, LR & SP, and returns via blr.
        # v3.0 used a 32-byte frame with LR at 24(r1): 24..55(r1) is the parameter area a CFM
        # callee may legally home r3..r10 into (MrC varargs callees such as printf do), which
        # would overwrite the saved LR and the SysV caller's frame.
        code.extend(struct.pack(">IIIIIIIIIIIIII",
            0x7C0802A6,                      # mflr  r0
            0x9421FFC0,                      # stwu  r1, -64(r1)
            0x90010038,                      # stw   r0, 56(r1)
            0x81820000 | (disp & 0xFFFF),    # lwz   r12, disp(r2)
            0x90410014,                      # stw   r2, 20(r1)
            0x800C0000,                      # lwz   r0, 0(r12)
            0x804C0004,                      # lwz   r2, 4(r12)
            0x7C0903A6,                      # mtctr r0
            0x4E800421,                      # bctrl
            0x80410014,                      # lwz   r2, 20(r1)
            0x80010038,                      # lwz   r0, 56(r1)
            0x38210040,                      # addi  r1, r1, 64
            0x7C0803A6,                      # mtlr  r0
            0x4E800020                       # blr
        ))
    align16(code)

    # Patch .text relocations:
    #   - R_PPC_REL24 (10): external calls -> CFM cross-TOC glue stubs
    #   - R_PPC_ADDR16_HA (6): lis rD, sym@ha -> addis rD, r2, delta@ha   (delta = target - toc_base)
    #   - R_PPC_ADDR16_LO (4): addi/lwz/stw rT, sym@l(rD) -> patch imm16 with delta@l
    #     Standard HA/LO arithmetic relative to r2, so data may lie anywhere within +/-2 GiB of the
    #     TOC base. (Up to v3.2 HA always became "ori rD,r2,0", which limited data to 32 KiB below the
    #     TOC; v3.3 still emits exactly that when delta@ha == 0, so in-range builds are unchanged.)
    text_idx = by_name[".text"]["idx"]
    toc_ha_rewrites = 0
    toc_lo_rewrites = 0
    for r in relas.get(".text", []):
        sym = syms[r["sym"]]
        rtype = r["type"]
        if rtype == 10 and sym["shndx"] == 0 and sym["name"] in imp_glue_off: # R_PPC_REL24
            pc = r["offset"]
            tgt = imp_glue_off[sym["name"]]
            delta = (tgt - pc) & 0x03FFFFFC
            orig_w = struct.unpack(">I", code[pc:pc+4])[0]
            new_w = (orig_w & 0xFC000003) | delta
            code[pc:pc+4] = struct.pack(">I", new_w)
        elif rtype == 10 and sym["shndx"] == text_idx: # Intra-module R_PPC_REL24
            pc = r["offset"]
            tgt = sym["value"] + r["addend"]
            delta = (tgt - pc) & 0x03FFFFFC
            orig_w = struct.unpack(">I", code[pc:pc+4])[0]
            new_w = (orig_w & 0xFC000003) | delta
            code[pc:pc+4] = struct.pack(">I", new_w)
        elif rtype in (4, 6) and sym["shndx"] == 0 and sym["name"] in data_imports:
            # v3.4 data import (e.g. MemAllocators' xKernelControlPagingForRange, a function-pointer
            # variable). CFM fills the import's TOC slot with the variable's address, so
            #   lis  rD, x@ha            -> lwz rD, slot(r2)        (rD = &x)
            #   op   rT, x+a@l(rD)       -> op  rT, a(rD)           (x's word at offset a)
            # The HA part of the addend must be zero; the LO addend stays as the displacement.
            insn_pc = r["offset"] - 2
            orig_w = struct.unpack(">I", code[insn_pc:insn_pc+4])[0]
            addend = r["addend"]
            if not -0x8000 <= addend <= 0x7FFF:
                raise RuntimeError(f"data import {sym['name']}: addend {addend} out of 16-bit range")
            if rtype == 6:
                if (orig_w >> 26) != 15 or ((orig_w >> 16) & 0x1F) != 0:
                    raise RuntimeError(f"R_PPC_ADDR16_HA at .text+{insn_pc:#x} is not 'lis' ({orig_w:#010x})")
                rD = (orig_w >> 21) & 0x1F
                slot = imp_toc_slot[sym["name"]] - toc_base
                new_w = (32 << 26) | (rD << 21) | (2 << 16) | (slot & 0xFFFF)     # lwz rD, slot(r2)
                code[insn_pc:insn_pc+4] = struct.pack(">I", new_w)
                toc_ha_rewrites += 1
            else:
                new_w = (orig_w & 0xFFFF0000) | (addend & 0xFFFF)
                code[insn_pc:insn_pc+4] = struct.pack(">I", new_w)
                toc_lo_rewrites += 1
        elif rtype in (4, 6) and sym["shndx"] in sec1_map:
            # ELF R_PPC_ADDR16_HA/LO r_offset points to the 2-byte immediate field (insn_pc + 2)
            insn_pc = r["offset"] - 2
            orig_w = struct.unpack(">I", code[insn_pc:insn_pc+4])[0]
            target_sec1_off = sec1_map[sym["shndx"]] + sym["value"] + r["addend"]
            delta = target_sec1_off - toc_base
            if not -0x80000000 <= delta <= 0x7FFFFFFF:
                raise RuntimeError(f"TOC delta {delta} out of 32-bit range for {sym['name']}")
            if rtype == 6: # R_PPC_ADDR16_HA: 'lis rD, sym@ha' (addis rD,0,imm) -> 'addis rD, r2, delta@ha'
                if (orig_w >> 26) != 15 or ((orig_w >> 16) & 0x1F) != 0:
                    raise RuntimeError(f"R_PPC_ADDR16_HA at .text+{insn_pc:#x} is not 'lis' ({orig_w:#010x})")
                rD = (orig_w >> 21) & 0x1F
                ha = ((delta + 0x8000) >> 16) & 0xFFFF
                # ha == 0: keep the v3.2 encoding 'ori rD,r2,0' (same value) so every PEF whose data
                # fits within 32 KiB of the TOC stays byte-identical to its verified v3.2 build.
                new_w = (0x60400000 | (rD << 16)) if ha == 0 else ((15 << 26) | (rD << 21) | (2 << 16) | ha)
                code[insn_pc:insn_pc+4] = struct.pack(">I", new_w)
                toc_ha_rewrites += 1
            else: # R_PPC_ADDR16_LO: patch low signed 16-bit displacement with delta
                new_w = (orig_w & 0xFFFF0000) | (delta & 0xFFFF)
                code[insn_pc:insn_pc+4] = struct.pack(">I", new_w)
                toc_lo_rewrites += 1
        else:
            # e.g. taking a function's address in code (ADDR16 against .text, which would need a
            # TVect), REL14, or ADDR32 in .text. Up to v3.0 these were silently left unpatched.
            raise RuntimeError(f"Unsupported .text relocation type {rtype} against {sym['name'] or '<section>'} "
                               f"(shndx {sym['shndx']}) at .text+{r['offset']:#x}")

    unsupported_rela = sorted(t for t in relas if t not in (".text", ".eh_frame") + tuple(sec1_names))
    if unsupported_rela:
        raise RuntimeError(f"Relocations against unsupported section(s) {unsupported_rela}")

    # Build Exported Symbols (TVects in sec 1 for functions, data offset for data exports)
    sym_by_name = {s["name"]: s for s in syms if s["bind"] == 1 and s["shndx"] != 0}
    export_entries = []      # (name, sym_class, sec_idx, sec_off)
    tvect_offsets = []       # offsets in sec 1 needing (RelocBySectC, RelocBySectD)
    exported_tvect = {}      # func_name -> sec 1 TVect offset

    cfm_thunk_off = {}       # func_name -> code offset of its CFM entry thunk

    def cfm_thunk(fn: str, s: dict | None = None) -> int:
        # Emit (once) the CFM entry thunk for a .text function and return its code offset.
        if fn in cfm_thunk_off:
            return cfm_thunk_off[fn]
        s = s or sym_by_name[fn]
        check_register_only_args(code, s["value"], s["size"], fn)
        off = len(code)
        bl_pc = off + 4 * len(CFM_THUNK_HEAD)
        bl = 0x48000001 | ((s["value"] - bl_pc) & 0x03FFFFFC)
        code.extend(struct.pack(">" + "I" * 8, *CFM_THUNK_HEAD, bl, *CFM_THUNK_TAIL))
        cfm_thunk_off[fn] = off
        return off

    for ename in export_list:
        if ename not in sym_by_name:
            continue
        s = sym_by_name[ename]
        if s["shndx"] == text_idx:
            tv_off = len(sec1)
            sec1.extend(struct.pack(">II", cfm_thunk(ename), toc_base))
            tvect_offsets.append(tv_off)
            exported_tvect[ename] = tv_off
            export_entries.append((ename, 2, 1, tv_off)) # kPEFTVectSymbol = 2
        else:
            d_off = sec1_map.get(s["shndx"], 0) + s["value"]
            export_entries.append((ename, 1, 1, d_off)) # kPEFDataSymbol = 1

    # Emit TVects for optional main/init/term entry points if not already emitted as exports
    entry_syms = entry_syms or {}
    entry_loc = {"main": (-1, 0), "init": (-1, 0), "term": (-1, 0)}
    for kind in ("main", "init", "term"):
        fn = entry_syms.get(kind)
        if fn and fn in sym_by_name and sym_by_name[fn]["shndx"] == text_idx:
            if fn in exported_tvect:
                entry_loc[kind] = (1, exported_tvect[fn])
            else:
                tv_off = len(sec1)
                sec1.extend(struct.pack(">II", cfm_thunk(fn), toc_base))
                tvect_offsets.append(tv_off)
                exported_tvect[fn] = tv_off
                entry_loc[kind] = (1, tv_off)
    align16(sec1)
    align16(code)

    # Patch R_PPC_ADDR32 (type == 1) relocations inside .rodata / .data (e.g. PageAllocatorExports)
    # In CFM PowerPC ABI, function pointers in data tables point to the target's sec 1 TVect
    # and require a RelocBySectD (0x4200) loader relocation to add section 1's runtime base.
    data_ptr_relocs = []
    for sname in sec1_names:
        if sname not in by_name or sname not in relas:
            continue
        base_off = sec1_map[by_name[sname]["idx"]]
        for r in relas[sname]:
            if r["type"] != 1: # R_PPC_ADDR32
                raise RuntimeError(f"Unsupported relocation type {r['type']} in {sname}+{r['offset']:#x}")
            sym = syms[r["sym"]]
            patch_off = base_off + r["offset"]
            if sym["name"] in exported_tvect:
                target_val = exported_tvect[sym["name"]] + r["addend"]
            elif sym["shndx"] == text_idx:
                # v3.5: a function pointer in data (e.g. a task entry or message-accept handler handed
                # to the kernel) needs a TVect. Non-exported functions get an internal one, [CFM entry
                # thunk, TOC], relocated like the exported TVects but absent from the export table.
                # Static functions are referenced through their section symbol plus addend.
                fofs = sym["value"] + r["addend"]
                fsym = next((t for t in syms if t["shndx"] == text_idx and t["type"] == 2
                             and t["value"] == fofs and t["name"]), None)
                if fsym is None:
                    raise RuntimeError(f"R_PPC_ADDR32 in {sname}+{r['offset']:#x} targets .text+{fofs:#x}, "
                                       f"which is not the start of a function")
                if fsym["name"] in exported_tvect:
                    target_val = exported_tvect[fsym["name"]]
                else:
                    target_val = len(sec1)
                    sec1.extend(struct.pack(">II", cfm_thunk(fsym["name"], fsym), toc_base))
                    tvect_offsets.append(target_val)
                    exported_tvect[fsym["name"]] = target_val   # reuse for later pointers to the same function
            elif sym["shndx"] in sec1_map:
                target_val = sec1_map[sym["shndx"]] + sym["value"] + r["addend"]
            else:
                raise RuntimeError(f"Unsupported R_PPC_ADDR32 target {sym['name']!r} in {sname}")
            sec1[patch_off:patch_off+4] = struct.pack(">I", target_val & 0xFFFFFFFF)
            data_ptr_relocs.append(patch_off)

    # 2. Build Loader Section (sec 2, kind=4)
    str_tbl = bytearray()
    str_cache = {}
    def add_str(s: str) -> int:
        if s in str_cache: return str_cache[s]
        off = len(str_tbl)
        str_tbl.extend(s.encode("ascii") + b"\x00")
        str_cache[s] = off
        return off

    # Imported Library Table (24 B each)
    imp_lib_tbl = bytearray()
    for lib, first_idx, cnt in imp_libs_ordered:
        noff = add_str(lib)
        imp_lib_tbl.extend(struct.pack(">IIIIIBBH", noff, 0, 0, cnt, first_idx, 0, 0, 0))

    # Imported Symbol Table (4 B each: class<<24 | name_off)
    imp_sym_tbl = bytearray()
    for _, sn in imp_syms_ordered:
        noff = add_str(sn)
        # Class 2 (TVect) for every import, data imports included: D11E4's own PageAllocator (MrC,
        # sha 5c736f96...) imports the data export xKernelControlPagingForRange with class 2 too.
        imp_sym_tbl.extend(struct.pack(">I", (2 << 24) | noff))

    # PEF Relocation Instructions for sec 1:
    #   1) RelocSetPosition + RelocBySectD (0x4200) for each R_PPC_ADDR32 pointer in .rodata/.data
    #   2) RelocSetPosition(toc_base) + RelocImportRun (0x4A00 | (n-1)) for import slots
    #   3) RelocBySectC (0x4000) + RelocBySectD (0x4200) for each exported TVect
    reloc_ops = bytearray()
    for poff in sorted(data_ptr_relocs):
        reloc_ops.extend(struct.pack(">HHH",
            0xA000 | ((poff >> 16) & 0x3FF), poff & 0xFFFF, 0x4200
        ))
    if imp_syms_ordered or tvect_offsets:
        reloc_ops.extend(struct.pack(">HH", 0xA000 | ((toc_base >> 16) & 0x3FF), toc_base & 0xFFFF))
        if imp_syms_ordered:
            # RelocImportRun: 0100101 + 9-bit (count-1)
            reloc_ops.extend(struct.pack(">H", 0x4A00 | ((len(imp_syms_ordered) - 1) & 0x1FF)))
        # The internal TVects start at a 16-byte boundary, so they need not follow the others.
        at = toc_base + 4 * len(imp_syms_ordered)
        for tv in tvect_offsets:
            if tv != at:
                reloc_ops.extend(struct.pack(">HH", 0xA000 | ((tv >> 16) & 0x3FF), tv & 0xFFFF))
            # Each TVect is [code_ptr, data_ptr] -> RelocBySectC (0x4000) + RelocBySectD (0x4200)
            reloc_ops.extend(struct.pack(">HH", 0x4000, 0x4200))
            at = tv + 8

    check_relocations(shdrs, syms, sec1_map, sec1, code, reloc_ops, list(imp_toc_slot.values()), tvect_offsets)

    reloc_hdr_tbl = bytearray()
    if reloc_ops:
        # 12-byte PEFLoaderRelocationHeader: sectionIndex(H), reservedA(H), relocCount(I), firstRelocOffset(I)
        reloc_hdr_tbl.extend(struct.pack(">HHII", 1, 0, len(reloc_ops) // 2, 0))

    # Exact Apple Export Hash Table
    exp_cnt = len(export_entries)
    hash_pow = 0
    while (1 << hash_pow) < max(1, exp_cnt):
        hash_pow += 1
    num_slots = 1 << hash_pow

    # Bucket exports by hash slot
    buckets = [[] for _ in range(num_slots)]
    for ename, sclass, sidx, soff in export_entries:
        hw = pef_compute_hash_word(ename.encode("ascii"))
        slot = pef_hash_index(hw, hash_pow)
        buckets[slot].append((hw, ename, sclass, sidx, soff))

    hash_slot_tbl = bytearray()
    exp_key_tbl = bytearray()
    exp_sym_tbl = bytearray()
    cur_idx = 0
    for slot in range(num_slots):
        b = buckets[slot]
        hash_slot_tbl.extend(struct.pack(">I", (len(b) << 18) | (cur_idx & 0x3FFFF)))
        for hw, ename, sclass, sidx, soff in b:
            noff = add_str(ename)
            exp_key_tbl.extend(struct.pack(">I", hw))
            exp_sym_tbl.extend(struct.pack(">IIh", (sclass << 24) | noff, soff, sidx))
            cur_idx += 1

    # Assemble Loader Section layout
    hdr_sz = 56
    reloc_hdr_off = hdr_sz + len(imp_lib_tbl) + len(imp_sym_tbl)
    reloc_inst_off = reloc_hdr_off + len(reloc_hdr_tbl)
    str_tbl_off = reloc_inst_off + len(reloc_ops)
    # Pad string table to 4-byte boundary before hash table
    while (str_tbl_off + len(str_tbl)) % 4:
        str_tbl.append(0)
    exp_hash_off = str_tbl_off + len(str_tbl)

    loader_hdr = struct.pack(">iIiIiIIIIIIIII",
        entry_loc["main"][0], entry_loc["main"][1],
        entry_loc["init"][0], entry_loc["init"][1],
        entry_loc["term"][0], entry_loc["term"][1],
        len(imp_libs_ordered),
        len(imp_syms_ordered),
        1 if reloc_ops else 0,
        reloc_inst_off,
        str_tbl_off,
        exp_hash_off,
        hash_pow,
        exp_cnt
    )
    loader = bytearray(loader_hdr) + imp_lib_tbl + imp_sym_tbl + reloc_hdr_tbl + reloc_ops + str_tbl + hash_slot_tbl + exp_key_tbl + exp_sym_tbl
    align16(loader)

    # 3. Assemble final PEF Container (40 B header + 3 * 28 B section headers = 124 B -> pad to 128 B)
    sec0_off = 128
    sec1_off = sec0_off + len(code)
    sec2_off = sec1_off + len(sec1)

    mac_epoch = int(time.time()) + 2082844800
    pef_hdr = struct.pack(">8s4sIIIIIHHI",
        b"Joy!peff", b"pwpc", 1, mac_epoch, 0, 0, 0, 3, 2, 0
    )
    sh0 = struct.pack(">iIIIIIBBBB", -1, 0, len(code), len(code), len(code), sec0_off, 0, 4, 4, 0)
    sh1 = struct.pack(">iIIIIIBBBB", -1, 0, len(sec1), len(sec1), len(sec1), sec1_off, 1, 1, 4, 0)
    sh2 = struct.pack(">iIIIIIBBBB", -1, 0, len(loader), len(loader), len(loader), sec2_off, 4, 4, 4, 0)

    pef = bytearray(pef_hdr) + sh0 + sh1 + sh2
    pef.extend(b"\x00" * (sec0_off - len(pef)))
    pef.extend(code)
    pef.extend(sec1)
    pef.extend(loader)

    out_pef.write_bytes(bytes(pef))
    return verify_pef(out_pef, export_list, len(data_ptr_relocs), toc_ha_rewrites, toc_lo_rewrites)

def verify_pef(pef_path: Path, expected_exports: list, data_ptr_reloc_cnt: int = 0, toc_ha: int = 0, toc_lo: int = 0):
    data = pef_path.read_bytes()
    assert data[:8] == b"Joy!peff" and data[8:12] == b"pwpc", "Bad PEF magic/arch"
    sec_cnt = struct.unpack(">H", data[32:34])[0]
    secs = [struct.unpack(">iIIIIIBBBB", data[40+i*28:68+i*28]) for i in range(sec_cnt)]
    sec1_off = secs[1][5]
    lo = secs[2][5]
    (m_sec, m_off, i_sec, i_off, t_sec, t_off, imp_lc, imp_sc, rel_sc, rel_io, str_o, eh_o, eh_p, exp_c) = struct.unpack(">iIiIiIIIIIIIII", data[lo:lo+56])
    str_base = lo + str_o
    num_slots = 1 << eh_p
    slot_base = lo + eh_o
    key_base  = slot_base + num_slots * 4
    sym_base  = key_base + exp_c * 4

    # Verify every expected export via exact Apple hash lookup
    resolved = []
    res_map = {}
    for name in expected_exports:
        hw = pef_compute_hash_word(name.encode("ascii"))
        slot = pef_hash_index(hw, eh_p)
        sval = struct.unpack(">I", data[slot_base+slot*4 : slot_base+slot*4+4])[0]
        cnt = sval >> 18
        first = sval & 0x3FFFF
        found = False
        for k in range(first, first + cnt):
            khw = struct.unpack(">I", data[key_base+k*4 : key_base+k*4+4])[0]
            if khw == hw:
                ca, vo, si = struct.unpack(">IIh", data[sym_base+k*10 : sym_base+k*10+10])
                noff = ca & 0xFFFFFF
                slen = hw >> 16
                sname = data[str_base+noff : str_base+noff+slen].decode("ascii")
                if sname == name:
                    found = True
                    resolved.append((name, ca >> 24, si, vo))
                    res_map[name] = (ca >> 24, si, vo)
                    break
        assert found, f"Hash lookup failed for export {name}!"

    # CFM entry-thunk self-check: every exported TVect must point at a 32-byte CFM entry thunk
    # whose `bl` lands inside the code section.
    sec0_off, code_len = secs[0][5], secs[0][4]
    thunks_checked = 0
    tvects = {vo: name for name, sclass, si, vo in resolved if sclass == 2}
    for kind, sec, off in (("main", m_sec, m_off), ("init", i_sec, i_off), ("term", t_sec, t_off)):
        if sec == 1:
            tvects.setdefault(off, f"<{kind}>")
    for vo, name in sorted(tvects.items()):
        c_off = struct.unpack(">I", data[sec1_off + vo : sec1_off + vo + 4])[0]
        words = struct.unpack(">8I", data[sec0_off + c_off : sec0_off + c_off + 32])
        assert words[:3] == CFM_THUNK_HEAD and words[4:] == CFM_THUNK_TAIL, f"{name}: TVect does not point at a CFM entry thunk"
        disp = words[3] & 0x03FFFFFC
        disp = disp - 0x04000000 if disp & 0x02000000 else disp
        tgt = c_off + 12 + disp
        assert (words[3] & 0xFC000003) == 0x48000001 and 0 <= tgt < code_len, f"{name}: CFM entry thunk bl target {tgt:#x} out of range"
        thunks_checked += 1

    # ABI Parity Self-Check for PageAllocatorExports (exact 64-byte / 16-word Apple D11E4 layout)
    abi_checked = False
    if "PageAllocatorExports" in res_map:
        _, _, exp_off = res_map["PageAllocatorExports"]
        words = struct.unpack(">16I", data[sec1_off + exp_off : sec1_off + exp_off + 64])
        assert words[0] == 0x6D656D61, f"PageAllocatorExports+0x00 != 'mema' (got {words[0]:#x})"
        assert words[1] == 0 and words[4] == 0 and words[15] == 0, "Reserved/initLate slots must be NULL"
        assert all(w == 0 for w in words[9:14]), "Variable-allocator slots +0x24..+0x34 must be NULL"
        expected_slots = {
            2: "PageAllocator_Create",
            3: "PageAllocator_Clone",
            5: "PageAllocator_Destroy",
            6: "PageAllocator_NewFixed",
            7: "PageAllocator_NewFixedAligned",
            8: "PageAllocator_DisposeFixed",
            14: "PageAllocator_Dump",
        }
        for widx, fname in expected_slots.items():
            want = res_map[fname][2]
            assert words[widx] == want, f"Slot +0x{widx*4:02x} ({fname}) mismatch: got 0x{words[widx]:08x}, want 0x{want:08x}"
        abi_checked = True

    return {
        "pef_size": len(data), "code_size": secs[0][4], "data_size": secs[1][4], "loader_size": secs[2][4],
        "imp_libs": imp_lc, "imp_syms": imp_sc, "data_ptr_relocs": data_ptr_reloc_cnt, "toc_ha": toc_ha, "toc_lo": toc_lo,
        "exports_verified": len(resolved), "abi_checked": abi_checked, "resolved": resolved,
        "cfm_thunks": thunks_checked
    }

if __name__ == "__main__":
    cfg_path = Path(sys.argv[1]).resolve()
    cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
    elf_p = Path(cfg["elf"])
    out_p = Path(cfg["out_pef"])
    if not elf_p.is_absolute() and not elf_p.exists():
        elf_p = cfg_path.parent.parent / elf_p
    if not out_p.is_absolute() and not out_p.parent.exists():
        out_p = cfg_path.parent.parent / out_p
    unknown = set(cfg.get("import_stack_words", {})) - set(cfg["imports"])
    if unknown:
        raise SystemExit(f"import_stack_words names symbols not in imports: {sorted(unknown)}")
    unknown = set(cfg.get("data_imports", [])) - set(cfg["imports"])
    if unknown:
        raise SystemExit(f"data_imports names symbols not in imports: {sorted(unknown)}")
    res = build_pef(elf_p, cfg["imports"], out_p, cfg["exports"], {k: cfg.get(k) for k in ("main", "init", "term")},
                    cfg.get("import_stack_words", {}), set(cfg.get("data_imports", [])))
    abi_tag = " | 64B mema ABI PASS" if res["abi_checked"] else ""
    print(f"[PEF PASS] {out_p.name}: {res['pef_size']:,} B (code={res['code_size']} B, data={res['data_size']} B, loader={res['loader_size']} B) | {res['imp_libs']} imp libs ({res['imp_syms']} syms) | {res['data_ptr_relocs']} data-ptr, {res['toc_ha']}HA/{res['toc_lo']}LO TOC relocs | {res['exports_verified']}/{len(cfg['exports'])} hash-verified exports | {res['cfm_thunks']} CFM entry thunks{abi_tag}")
