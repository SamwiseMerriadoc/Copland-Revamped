/*
 * elf2pef.c — Copland D11E4 PowerPC ELF32 -> Apple PEF (Joy!peff / pwpc) packager, C99 port of
 * tools/binary-analysis/elf2pef.py v3.6 (ADR-0009 Phase 2). Same manifest, same output bytes:
 * the equivalence gate (tools/host/check_toolchain_equivalence.sh) builds every config/pef manifest
 * with both and compares the PEFs with the 4-byte container timestamp (bytes 16..19) masked.
 *
 * usage: elf2pef <manifest.json>
 *
 * Layout (see elf2pef.py for the full history of each rule):
 *   sec 0 (code)   .text unmodified + CFM cross-TOC import glue + 32-byte CFM entry thunks
 *   sec 1 (data)   .rodata/.data/.bss + TOC (4-byte import slots, 8-byte TVects)
 *   sec 2 (loader) imported libraries/symbols, relocations, strings, export hash table
 * Timestamp: the PEF container's dateTimeStamp is the current time, as in the Python tool, unless
 * SOURCE_DATE_EPOCH is set (reproducible builds; the Python tool does not read it).
 *
 * C99-only manifest key (2026-12-23): "code_addresses": true lets code take the address of a function of
 * the same fragment (R_PPC_ADDR16_HA/LO against .text, what C function pointers assigned at run time
 * compile to). Each target gets one TOC word after the import slots, relocated with the code section's
 * base, and the "lis rX,f@ha / addi rY,rX,f@l" pair becomes "lwz rX,word(r2) / addi rY,rX,0". The value is
 * the plain code address: it may only be called from the same fragment (same r2). A pointer that leaves the
 * fragment must still come from data (R_PPC_ADDR32, a transition vector).
 *
 * C99-only manifest key (2026-12-18; not in elf2pef.py, so the equivalence gate skips manifests that
 * use it): "reexports": {"Symbol": "Library", ...} adds each symbol to the imports (a TOC slot, no call
 * glue) and exports it as a re-exported import (PEF section index -3, value = imported-symbol index),
 * the form D11E4's own TextCommon uses for TECCreateConverter. The OpenCarbon library (fragment
 * "CarbonLib") uses it to pass most Carbon names straight to the D11E4 library that already exports them.
 * Manifests without the key produce the same bytes and report line as before.
 *
 * C99-only manifest key (2026-12-23): "import_names": {"SourceName": "PEFName", ...} imports the source's
 * symbol under another name, for a plug-in that uses a library's export of the same name as one of its
 * own. A data import renamed this way gets the data symbol class. Skipped by the equivalence gate like
 * "reexports".
 *
 * C99-only manifest keys (2026-12-24, optional, default off): "code_pointers": true and
 * "tvect_pointers": ["Fn", ...], for a module that keeps ordinary C function pointers inside the
 * fragment (lwIP, the Open Transport glue):
 *   - a function pointer stored in .data/.rodata (R_PPC_ADDR32 against .text) is the plain code address,
 *     one RelocBySectC word, instead of a transition vector; exported functions and the ones named in
 *     "tvect_pointers" (callbacks that CFM or the caller invokes through a TVect) still get a TVect;
 *   - the address of a function taken in code (lis/addi pair, R_PPC_ADDR16_HA/LO against .text) is loaded
 *     from a one-word RelocBySectC slot appended to the data section (one slot per function, 4-byte
 *     aligned): the lis becomes addis rD,r2,ha (ori rD,r2,0 when ha is 0), the addi becomes lwz rD,lo(rD).
 *     Only lis/addi pairs are supported and the target must be the start of a function.
 *   Every relocated word gets its own RelocSetPosition + RelocBySectC (no run-length merging).
 *   Errors: "code_pointers" not a boolean; "tvect_pointers" not a list of strings, or non-empty without
 *   "code_pointers": true, or naming something that is no function defined in the object.
 *   Without the keys the output is byte-identical to before: tools/host/check_elf2pef_old_new.sh
 *   (`make elf2pef-eq`) compares every manifest whose ELF is built; the cases are the codeptr_* ones of
 *   tests/unit/test_elf2pef_synthetic.c. Skipped by the Python equivalence gate like "reexports".
 *
 * v3.6 (2026-12-22): internal TVects that do not directly follow the exported ones are relocated
 * (through v3.5 the data section's 16-byte padding between them shifted or lost their relocations),
 * and a final self-check stops the build if the emitted relocations do not match the ELF input.
 */
#include "coplandhost/buf.h"
#include "coplandhost/elf32.h"
#include "coplandhost/json.h"
#include "coplandhost/pef.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------------------- constants */
static const char *const SEC1_NAMES[] = {".rodata", ".rodata.str1.4", ".rodata.str1.1", ".data", ".bss"};
#define N_SEC1 (sizeof SEC1_NAMES / sizeof SEC1_NAMES[0])

static const uint32_t CFM_THUNK_HEAD[3] = {0x7C0802A6u, 0x90010008u, 0x9421FFC0u};
static const uint32_t CFM_THUNK_TAIL[4] = {0x38210040u, 0x80010008u, 0x7C0803A6u, 0x4E800020u};

/* ------------------------------------------------------------------------------- small helpers */
typedef struct {
    char **v;
    size_t n;
} strlist;

static void sl_add(strlist *l, const char *s)
{
    l->v = (char **)ch_xrealloc(l->v, (l->n + 1) * sizeof *l->v);
    l->v[l->n++] = (char *)s;
}

static long sl_find(const strlist *l, const char *s)
{
    for (size_t k = 0; k < l->n; k++)
        if (strcmp(l->v[k], s) == 0)
            return (long)k;
    return -1;
}

typedef struct {
    char **name;
    int64_t *val;
    size_t n;
} strmap;   /* insertion-ordered name -> integer map (Python dict) */

static int64_t *sm_get(const strmap *m, const char *name)
{
    for (size_t k = 0; k < m->n; k++)
        if (strcmp(m->name[k], name) == 0)
            return &m->val[k];
    return NULL;
}

static void sm_set(strmap *m, const char *name, int64_t v)
{
    int64_t *p = sm_get(m, name);
    if (p) {
        *p = v;
        return;
    }
    m->name = (char **)ch_xrealloc(m->name, (m->n + 1) * sizeof *m->name);
    m->val = (int64_t *)ch_xrealloc(m->val, (m->n + 1) * sizeof *m->val);
    m->name[m->n] = (char *)name;
    m->val[m->n] = v;
    m->n++;
}

/* ------------------------------------------------------------------------------- exit-time cleanup
 * elf2pef is a one-shot tool, but ch_die() exits from anywhere mid-build and LeakSanitizer checks
 * every exit path, so each run-scoped allocation is registered here: EF_DIE() unwinds the whole
 * registry before ch_die() exits, and success paths unwind back to their own mark. Entries are
 * only heap pointers and addresses of stack locals / struct members whose frames are still alive
 * when a release runs. TRK_PTRPTR frees the block currently held by the pointed-to variable, so
 * ch_xrealloc growth (strlist.v, strmap.name/val, tvects, dptr) stays tracked. Library-internal
 * ch_die() calls (ch_x* OOM, ch_elf_parse) are not intercepted; the synthetic tests never hit them. */
typedef enum { TRK_FREE, TRK_BUF, TRK_PTRPTR, TRK_ELF, TRK_CJ } trk_kind;

typedef struct {
    void *p;
    trk_kind k;
} trk_entry;

#define TRK_MAX 64
static trk_entry g_trk[TRK_MAX];
static size_t g_ntrk;

static void trk_release(size_t mark)
{
    while (g_ntrk > mark) {
        trk_entry *e = &g_trk[--g_ntrk];
        switch (e->k) {
        case TRK_FREE:
            free(e->p);
            break;
        case TRK_BUF:
            ch_buf_free((ch_buf *)e->p);
            break;
        case TRK_PTRPTR: {
            void **pp = (void **)e->p;
            free(*pp);
            *pp = NULL;
            break;
        }
        case TRK_ELF:
            ch_elf_free((ch_elf *)e->p);
            break;
        case TRK_CJ:
            cj_free((cj_value *)e->p);
            break;
        }
    }
}

/* The message is formatted into a stack buffer before the registry unwinds: die messages borrow
 * strings owned by registered blocks (ELF symbol names, manifest keys), so reading them after a
 * release would be a use-after-free. */
#define EF_DIE(...)                                                                              \
    do {                                                                                        \
        char ef_msg_[2048];                                                                    \
        snprintf(ef_msg_, sizeof ef_msg_, __VA_ARGS__);                                        \
        trk_release(0);                                                                        \
        ch_die("%s", ef_msg_);                                                                 \
    } while (0)

static void trk_add(void *p, trk_kind k)
{
    if (g_ntrk >= TRK_MAX)
        EF_DIE("internal: allocation tracking overflow (%d)", TRK_MAX);
    g_trk[g_ntrk].p = p;
    g_trk[g_ntrk].k = k;
    g_ntrk++;
}

static uint32_t rd32(const ch_buf *b, size_t off)
{
    if (off + 4 > b->len)
        EF_DIE("internal: read past the end of a section (offset %lu, size %lu)", (unsigned long)off,
               (unsigned long)b->len);
    return ch_rd32(b->p + off);
}

static void wr32(ch_buf *b, size_t off, uint32_t v)
{
    if (off + 4 > b->len)
        EF_DIE("internal: write past the end of a section (offset %lu, size %lu)", (unsigned long)off,
               (unsigned long)b->len);
    ch_wr32(b->p + off, v);
}

/* Python's (x >> 16) on an arbitrary-precision signed integer (floor division by 65536). */
static int64_t floor_shr16(int64_t x) { return x >= 0 ? x / 65536 : -((-x + 65535) / 65536); }

/* Which manifest strings are in a JSON object / array. */
static const char *map_lookup(const cj_value *obj, const char *key) { return cj_str(cj_get(obj, key)); }

static int list_contains(const cj_value *arr, const char *s)
{
    if (!arr || arr->type != CJ_ARRAY)
        return 0;
    for (size_t k = 0; k < arr->count; k++)
        if (arr->items[k].type == CJ_STRING && strcmp(arr->items[k].string, s) == 0)
            return 1;
    return 0;
}

/* ------------------------------------------------------------------------------- build state */
typedef struct {
    ch_elf elf;
    ch_buf code, sec1;
    long *sec1_map;            /* by section index: offset in sec 1, or -1 */
    int text_idx;
    strmap cfm_thunk_off;      /* function -> code offset of its CFM entry thunk */
    strmap exported_tvect;     /* function -> sec 1 TVect offset */
    uint32_t toc_base;
    /* "code_pointers" mode (modules that keep ordinary C function pointers inside the fragment): a pointer to a function is the plain
     * code address (RelocBySectC word), not a transition vector; only the functions named in "tvect_pointers" still get TVects.
     * Code that takes a function's address (lis/addi pair) loads it from a one-word data slot instead: addis rD,r2,ha / lwz rD,lo(rD). */
    int code_pointers;
    const cj_value *tvect_pointers;
    uint32_t *cslot_fofs, *cslot_off, *cptr;   /* slot: code offset of the function and its data offset; cptr: all 'C' words */
    size_t ncslot, ncptr;
} build;

static void check_register_only_args(const ch_buf *code, uint32_t fstart, uint32_t fsize, const char *fname)
{
    int64_t frame = 0;
    for (uint64_t off = fstart; off < (uint64_t)fstart + fsize; off += 4) {
        uint32_t w = rd32(code, (size_t)off);
        if ((w & 0xFFFF0000u) == 0x94210000u) {                      /* stwu r1,-N(r1) */
            frame = 0x10000 - (int64_t)(w & 0xFFFFu);
            break;
        }
        if ((w & 0xFC1FFFFFu) == 0x7C01016Eu)                         /* stwux rS,r1,rB */
            EF_DIE("%s: dynamic stack frame (stwux) is not supported for CFM entry", fname);
    }
    for (uint64_t off = fstart; off < (uint64_t)fstart + fsize; off += 4) {
        uint32_t w = rd32(code, (size_t)off);
        uint32_t op = w >> 26, ra = (w >> 16) & 0x1Fu;
        int64_t disp = (int64_t)(w & 0xFFFFu);
        if (disp & 0x8000)
            disp -= 0x10000;
        if (ra == 1 && (op == 14 || (op >= 32 && op <= 47)) && disp >= frame + 8)
            EF_DIE("%s: accesses caller frame at %lld(r1) (frame %lld): stack-passed arguments/varargs cannot be "
                   "bridged by the CFM entry thunk", fname, (long long)disp, (long long)frame);
    }
}

static uint32_t cfm_thunk(build *b, const ch_sym *s)
{
    int64_t *have = sm_get(&b->cfm_thunk_off, s->name);
    if (have)
        return (uint32_t)*have;
    check_register_only_args(&b->code, s->value, s->size, s->name);
    uint32_t off = (uint32_t)b->code.len;
    uint32_t bl_pc = off + 4u * 3u;
    uint32_t bl = 0x48000001u | ((s->value - bl_pc) & 0x03FFFFFCu);
    for (int k = 0; k < 3; k++)
        ch_buf_u32(&b->code, CFM_THUNK_HEAD[k]);
    ch_buf_u32(&b->code, bl);
    for (int k = 0; k < 4; k++)
        ch_buf_u32(&b->code, CFM_THUNK_TAIL[k]);
    sm_set(&b->cfm_thunk_off, s->name, off);
    return off;
}

static void emit_tvect(build *b, const ch_sym *s, uint32_t *tv_off)
{
    *tv_off = (uint32_t)b->sec1.len;
    uint32_t thunk = cfm_thunk(b, s);
    ch_buf_u32(&b->sec1, thunk);
    ch_buf_u32(&b->sec1, b->toc_base);
}

/* ------------------------------------------------------------------------------- verification */
typedef struct {
    int abi_checked;
    size_t exports_verified, cfm_thunks;
    uint32_t sec_size[3];
    uint32_t imp_libs, imp_syms;
} verify_result;

#define VERIFY(cond, ...) do { if (!(cond)) EF_DIE(__VA_ARGS__); } while (0)

static void verify_pef(const ch_buf *pef, const cj_value *exports, verify_result *vr)
{
    const size_t mark = g_ntrk;
    const uint8_t *d = pef->p;
    VERIFY(pef->len >= 128 && memcmp(d, "Joy!peffpwpc", 12) == 0, "Bad PEF magic/arch");
    uint16_t nsec = ch_rd16(d + 32);
    VERIFY(nsec >= 3, "PEF has %u sections, expected 3", (unsigned)nsec);
    uint32_t soff[3], slen[3];
    for (int i = 0; i < 3; i++) {
        soff[i] = ch_rd32(d + 40 + 28 * i + 20);
        slen[i] = ch_rd32(d + 40 + 28 * i + 16);
        vr->sec_size[i] = slen[i];
    }
    uint32_t lo = soff[2];
    const uint8_t *L = d + lo;
    int32_t m_sec = (int32_t)ch_rd32(L), i_sec = (int32_t)ch_rd32(L + 8), t_sec = (int32_t)ch_rd32(L + 16);
    uint32_t m_off = ch_rd32(L + 4), i_off = ch_rd32(L + 12), t_off = ch_rd32(L + 20);
    vr->imp_libs = ch_rd32(L + 24);
    vr->imp_syms = ch_rd32(L + 28);
    uint32_t str_o = ch_rd32(L + 40), eh_o = ch_rd32(L + 44), eh_p = ch_rd32(L + 48), exp_c = ch_rd32(L + 52);
    size_t str_base = lo + str_o, slot_base = lo + eh_o;
    size_t key_base = slot_base + ((size_t)1 << eh_p) * 4, sym_base = key_base + (size_t)exp_c * 4;

    /* resolved TVects: offset -> name (for the thunk check), plus PageAllocatorExports lookups */
    uint32_t *tv_off = (uint32_t *)ch_xmalloc((exports->count + 3) * sizeof *tv_off);
    const char **tv_name = (const char **)ch_xmalloc((exports->count + 3) * sizeof *tv_name);
    trk_add(tv_off, TRK_FREE);
    trk_add(tv_name, TRK_FREE);
    size_t ntv = 0;
    strmap res_off = {0};
    trk_add(&res_off.name, TRK_PTRPTR);
    trk_add(&res_off.val, TRK_PTRPTR);
    for (size_t e = 0; e < exports->count; e++) {
        const char *name = exports->items[e].string;
        size_t nlen = strlen(name);
        uint32_t hw = ch_pef_hash_word((const uint8_t *)name, nlen);
        uint32_t slot = ch_pef_hash_index(hw, eh_p);
        uint32_t sval = ch_rd32(d + slot_base + slot * 4);
        uint32_t cnt = sval >> 18, first = sval & 0x3FFFFu;
        int found = 0;
        for (uint32_t k = first; k < first + cnt; k++) {
            if (ch_rd32(d + key_base + k * 4) != hw)
                continue;
            const uint8_t *sp = d + sym_base + (size_t)k * 10;
            uint32_t ca = ch_rd32(sp), vo = ch_rd32(sp + 4);
            uint32_t noff = ca & 0xFFFFFFu, slen2 = hw >> 16;
            if (slen2 == nlen && memcmp(d + str_base + noff, name, nlen) == 0) {
                found = 1;
                vr->exports_verified++;
                sm_set(&res_off, name, vo);
                if ((ca >> 24) == CH_PEF_TVECT_SYMBOL) {
                    size_t j;
                    for (j = 0; j < ntv; j++)
                        if (tv_off[j] == vo)
                            break;
                    if (j == ntv) {
                        tv_off[ntv] = vo;
                        tv_name[ntv++] = name;
                    }
                }
                break;
            }
        }
        VERIFY(found, "Hash lookup failed for export %s!", name);
    }
    const int32_t esec[3] = {m_sec, i_sec, t_sec};
    const uint32_t eoff[3] = {m_off, i_off, t_off};
    static const char *const ekind[3] = {"<main>", "<init>", "<term>"};
    for (int k = 0; k < 3; k++) {
        if (esec[k] != 1)
            continue;
        size_t j;
        for (j = 0; j < ntv; j++)
            if (tv_off[j] == eoff[k])
                break;
        if (j == ntv) {
            tv_off[ntv] = eoff[k];
            tv_name[ntv++] = ekind[k];
        }
    }
    for (size_t j = 0; j < ntv; j++) {
        uint32_t c_off = ch_rd32(d + soff[1] + tv_off[j]);
        const uint8_t *w = d + soff[0] + c_off;
        int ok = 1;
        for (int k = 0; k < 3; k++)
            ok &= ch_rd32(w + 4 * k) == CFM_THUNK_HEAD[k];
        for (int k = 0; k < 4; k++)
            ok &= ch_rd32(w + 16 + 4 * k) == CFM_THUNK_TAIL[k];
        VERIFY(ok, "%s: TVect does not point at a CFM entry thunk", tv_name[j]);
        uint32_t bl = ch_rd32(w + 12);
        int64_t disp = (int64_t)(bl & 0x03FFFFFCu);
        if (disp & 0x02000000)
            disp -= 0x04000000;
        int64_t tgt = (int64_t)c_off + 12 + disp;
        VERIFY((bl & 0xFC000003u) == 0x48000001u && tgt >= 0 && tgt < (int64_t)slen[0],
               "%s: CFM entry thunk bl target %#llx out of range", tv_name[j], (long long)tgt);
        vr->cfm_thunks++;
    }
    int64_t *pae = sm_get(&res_off, "PageAllocatorExports");
    if (pae) {
        const uint8_t *w = d + soff[1] + (uint32_t)*pae;
        uint32_t words[16];
        for (int k = 0; k < 16; k++)
            words[k] = ch_rd32(w + 4 * k);
        VERIFY(words[0] == 0x6D656D61u, "PageAllocatorExports+0x00 != 'mema' (got %#x)", (unsigned)words[0]);
        VERIFY(words[1] == 0 && words[4] == 0 && words[15] == 0, "Reserved/initLate slots must be NULL");
        for (int k = 9; k < 14; k++)
            VERIFY(words[k] == 0, "Variable-allocator slots +0x24..+0x34 must be NULL");
        static const struct { int slot; const char *fn; } want[] = {
            {2, "PageAllocator_Create"}, {3, "PageAllocator_Clone"}, {5, "PageAllocator_Destroy"},
            {6, "PageAllocator_NewFixed"}, {7, "PageAllocator_NewFixedAligned"},
            {8, "PageAllocator_DisposeFixed"}, {14, "PageAllocator_Dump"}};
        for (size_t k = 0; k < sizeof want / sizeof want[0]; k++) {
            int64_t *v = sm_get(&res_off, want[k].fn);
            VERIFY(v, "Hash lookup failed for export %s!", want[k].fn);
            VERIFY(words[want[k].slot] == (uint32_t)*v, "Slot +0x%02x (%s) mismatch: got 0x%08x, want 0x%08x",
                   want[k].slot * 4, want[k].fn, (unsigned)words[want[k].slot], (unsigned)*v);
        }
        vr->abi_checked = 1;
    }
    trk_release(mark);
}

/* Each "reexports" name must be in the export hash table as a TVect re-export (section -3) whose value
 * is the index of an imported symbol of that name, from the named library. Returns the count checked. */
static size_t verify_reexports(const ch_buf *pef, const cj_value *reexports)
{
    const uint8_t *d = pef->p;
    uint32_t lo = ch_rd32(d + 40 + 28 * 2 + 20);
    const uint8_t *L = d + lo;
    uint32_t n_libs = ch_rd32(L + 24), n_imps = ch_rd32(L + 28);
    uint32_t str_o = ch_rd32(L + 40), eh_o = ch_rd32(L + 44), eh_p = ch_rd32(L + 48), exp_c = ch_rd32(L + 52);
    size_t str_base = lo + str_o, slot_base = lo + eh_o, lib_base = lo + CH_PEF_LOADER_HEADER_SIZE;
    size_t imp_base = lib_base + (size_t)n_libs * 24;
    size_t key_base = slot_base + ((size_t)1 << eh_p) * 4, sym_base = key_base + (size_t)exp_c * 4;
    size_t checked = 0;
    for (size_t e = 0; e < reexports->count; e++) {
        const char *name = reexports->keys[e], *lib = reexports->items[e].string;
        size_t nlen = strlen(name);
        uint32_t hw = ch_pef_hash_word((const uint8_t *)name, nlen);
        uint32_t sval = ch_rd32(d + slot_base + ch_pef_hash_index(hw, eh_p) * 4);
        int found = 0;
        for (uint32_t k = sval & 0x3FFFFu; k < (sval & 0x3FFFFu) + (sval >> 18) && !found; k++) {
            const uint8_t *sp = d + sym_base + (size_t)k * 10;
            uint32_t ca = ch_rd32(sp), idx = ch_rd32(sp + 4);
            if (ch_rd32(d + key_base + k * 4) != hw || memcmp(d + str_base + (ca & 0xFFFFFFu), name, nlen + 1) != 0)
                continue;
            VERIFY((ca >> 24) == CH_PEF_TVECT_SYMBOL && ch_rd16(sp + 8) == 0xFFFDu && idx < n_imps,
                   "re-export %s: not a TVect re-export of an imported symbol", name);
            VERIFY(memcmp(d + str_base + (ch_rd32(d + imp_base + 4 * (size_t)idx) & 0xFFFFFFu), name, nlen + 1) == 0,
                   "re-export %s: points at the wrong imported symbol", name);
            int lib_ok = 0;
            for (uint32_t l = 0; l < n_libs; l++) {
                const uint8_t *lp = d + lib_base + 24 * (size_t)l;
                uint32_t first = ch_rd32(lp + 16), cnt = ch_rd32(lp + 12);
                if (idx >= first && idx < first + cnt)
                    lib_ok = strcmp((const char *)(d + str_base + ch_rd32(lp)), lib) == 0;
            }
            VERIFY(lib_ok, "re-export %s: its import is not from %s", name, lib);
            found = 1;
        }
        VERIFY(found, "Hash lookup failed for re-export %s!", name);
        checked++;
    }
    return checked;
}

/* ------------------------------------------------------------------------------- string table */
typedef struct {
    ch_buf tbl;
    strmap cache;
} strtab;

static uint32_t add_str(strtab *t, const char *s)
{
    int64_t *have = sm_get(&t->cache, s);
    if (have)
        return (uint32_t)*have;
    uint32_t off = (uint32_t)t->tbl.len;
    for (const char *c = s; *c; c++)
        if ((unsigned char)*c >= 0x80)
            EF_DIE("name %s is not ASCII", s);
    ch_buf_put(&t->tbl, s, strlen(s) + 1);
    sm_set(&t->cache, s, off);
    return off;
}

/* ------------------------------------------------------------------------------- relocation self-check */
/* Before anything is written: decode the relocation instructions just emitted and hold them against
 * the ELF input. Every import slot, both words of every TVect and every R_PPC_ADDR32 of a data
 * section must be relocated, with the right section base; nothing else may be; and a function pointer
 * must reach the TVect of the function the ELF names. One pass over each table. */
static void check_relocations(const build *b, const ch_buf *relocs, const uint32_t *imp_slot, size_t nimp,
                              const uint32_t *tvects, size_t ntvects, uint32_t code_words, size_t ncode)
{
    const ch_elf *E = &b->elf;
    const size_t mark = g_ntrk, len = b->sec1.len;
    char *kind = (char *)ch_xmalloc(len + 1); /* by data offset: 0, or 'C'ode, 'D'ata, 'I'mport */
    memset(kind, 0, len + 1);
    trk_add(kind, TRK_FREE);
    size_t pos = 0, done = 0, want = nimp + 2 * ntvects + ncode;
    for (size_t o = 0; o + 2 <= relocs->len; o += 2) {
        uint16_t op = ch_rd16(relocs->p + o);
        if ((op & 0xFC00u) == 0xA000u && o + 4 <= relocs->len) { /* RelocSetPosition */
            pos = ((size_t)(op & 0x3FFu) << 16) | ch_rd16(relocs->p + (o += 2));
            continue;
        }
        char k = (op & 0xFE00u) == 0x4000u ? 'C' : (op & 0xFE00u) == 0x4200u ? 'D' : (op & 0xFE00u) == 0x4A00u ? 'I' : 0;
        if (!k)
            EF_DIE("relocation self-check: unexpected instruction %#06x", (unsigned)op);
        for (unsigned run = (op & 0x1FFu) + 1u; run; run--, pos += 4, done++) {
            if (pos + 4 > len || kind[pos])
                EF_DIE("relocation self-check: data+%#lx is relocated twice or lies outside the section",
                       (unsigned long)pos);
            kind[pos] = k;
        }
    }
    for (size_t k = 0; k < nimp; k++)
        if (kind[imp_slot[k]] != 'I')
            EF_DIE("relocation self-check: import slot at data+%#x is not relocated", (unsigned)imp_slot[k]);
    for (size_t k = 0; k < ncode; k++)
        if (kind[code_words + 4 * k] != 'C' || rd32(&b->sec1, code_words + 4 * k) >= b->code.len)
            EF_DIE("relocation self-check: code address at data+%#x is not relocated", (unsigned)(code_words + 4 * k));
    for (size_t k = 0; k < ntvects; k++)
        if (kind[tvects[k]] != 'C' || kind[tvects[k] + 4] != 'D')
            EF_DIE("relocation self-check: transition vector at data+%#x is not relocated", (unsigned)tvects[k]);
    for (int i = 0; i < E->nsh; i++) { /* the ELF's own tables, not the grouping used to build */
        const ch_shdr *s = &E->sh[i];
        if ((s->type != CH_SHT_RELA && s->type != 9 /* SHT_REL */) || s->info >= (uint32_t)E->nsh)
            continue;
        const ch_shdr *t = &E->sh[s->info];
        if (!(t->flags & CH_SHF_ALLOC) || strcmp(t->name, ".eh_frame") == 0)
            continue;
        if (s->type != CH_SHT_RELA)
            EF_DIE("relocation self-check: %s: SHT_REL relocations are not supported", s->name);
        if (strcmp(t->name, ".text") == 0) { /* resolved in the code, no loader relocation */
            if (t->idx != b->text_idx)
                EF_DIE("relocation self-check: %s belongs to a .text section that is not laid out", s->name);
            continue;
        }
        if (s->size >= 12 && b->sec1_map[t->idx] < 0)
            EF_DIE("relocation self-check: %s belongs to a %s section that is not laid out", s->name, t->name);
        for (size_t k = 0; k < s->size / 12; k++, want++) {
            const uint8_t *r = s->bytes + 12 * k;
            uint32_t off = ch_rd32(r), addend = ch_rd32(r + 8);
            const ch_sym *y = &E->sym[ch_rd32(r + 4) >> 8];
            size_t at = (size_t)b->sec1_map[t->idx] + off;
            if (at + 4 > len || (kind[at] != 'D' && !(b->code_pointers && kind[at] == 'C')))
                EF_DIE("relocation self-check: %s+%#x (%s) is not relocated", t->name, (unsigned)off, y->name);
            uint32_t v = rd32(&b->sec1, at);
            if (kind[at] == 'C') {
                if (y->shndx != b->text_idx || v != y->value + addend)
                    EF_DIE("relocation self-check: %s+%#x code pointer does not hold .text+%#x", t->name, (unsigned)off,
                           (unsigned)(y->value + addend));
            } else if (y->shndx == b->text_idx) {
                if (v >= len || len - v < 8 || kind[v] != 'C')
                    EF_DIE("relocation self-check: %s+%#x does not point at a transition vector", t->name,
                           (unsigned)off);
                uint32_t thunk = rd32(&b->sec1, v), bl = rd32(&b->code, (size_t)thunk + 12);
                if (((bl - 0x48000001u) & 0x03FFFFFCu) != ((y->value + addend - (thunk + 12)) & 0x03FFFFFCu))
                    EF_DIE("relocation self-check: %s+%#x points at the transition vector of another function than "
                           ".text+%#x (two functions with one name?)", t->name, (unsigned)off,
                           (unsigned)(y->value + addend));
            } else if (y->shndx >= E->nsh || b->sec1_map[y->shndx] < 0 ||
                       v != (uint32_t)b->sec1_map[y->shndx] + y->value + addend) {
                EF_DIE("relocation self-check: %s+%#x does not point at '%s'", t->name, (unsigned)off, y->name);
            }
        }
    }
    for (size_t k = 0; k < b->ncslot; k++, want++)
        if (b->cslot_off[k] + 4 > len || kind[b->cslot_off[k]] != 'C' || rd32(&b->sec1, b->cslot_off[k]) != b->cslot_fofs[k])
            EF_DIE("relocation self-check: code pointer slot at data+%#x is wrong", (unsigned)b->cslot_off[k]);
    if (done != want)
        EF_DIE("relocation self-check: %lu words relocated, %lu expected", (unsigned long)done, (unsigned long)want);
    trk_release(mark);
}

/* ------------------------------------------------------------------------------- main build */
typedef struct {
    const char *name, *lib;
} impsym;

/* An import's library: from "imports", else from "reexports". */
static const char *imp_lib(const cj_value *imports, const cj_value *reexports, const char *name)
{
    const char *l = map_lookup(imports, name);
    return l ? l : map_lookup(reexports, name);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static void build_pef(const char *elf_path, const cj_value *cfg, const char *out_path)
{
    const size_t mark = g_ntrk;
    const cj_value *imports = cj_get(cfg, "imports");
    const cj_value *exports = cj_get(cfg, "exports");
    const cj_value *stack_words = cj_get(cfg, "import_stack_words");
    const cj_value *data_imports = cj_get(cfg, "data_imports");
    const cj_value *reexports = cj_get(cfg, "reexports");
    const cj_value *import_names = cj_get(cfg, "import_names");

    ch_buf raw;
    ch_buf_init(&raw);
    trk_add(&raw, TRK_BUF);
    if (ch_read_file(elf_path, &raw) != 0)
        EF_DIE("cannot read %s", elf_path);
    build B;
    memset(&B, 0, sizeof B);
    trk_add(&B.elf, TRK_ELF);
    trk_add(&B.cfm_thunk_off.name, TRK_PTRPTR);
    trk_add(&B.cfm_thunk_off.val, TRK_PTRPTR);
    trk_add(&B.exported_tvect.name, TRK_PTRPTR);
    trk_add(&B.exported_tvect.val, TRK_PTRPTR);
    trk_add(&B.cslot_fofs, TRK_PTRPTR);
    trk_add(&B.cslot_off, TRK_PTRPTR);
    trk_add(&B.cptr, TRK_PTRPTR);
    {
        const cj_value *cp = cj_get(cfg, "code_pointers");
        if (cp && cp->type != CJ_TRUE && cp->type != CJ_FALSE)
            EF_DIE("\"code_pointers\" must be true or false");
        B.code_pointers = cp && cp->type == CJ_TRUE;
        B.tvect_pointers = cj_get(cfg, "tvect_pointers");
        if (B.tvect_pointers) {
            if (B.tvect_pointers->type != CJ_ARRAY)
                EF_DIE("\"tvect_pointers\" must be a list of function names");
            for (size_t k = 0; k < B.tvect_pointers->count; k++)
                if (B.tvect_pointers->items[k].type != CJ_STRING)
                    EF_DIE("\"tvect_pointers\" must be a list of function names");
            if (!B.code_pointers && B.tvect_pointers->count)
                EF_DIE("\"tvect_pointers\" has no effect without \"code_pointers\": true");
        }
    }
    ch_elf_parse(raw.p, raw.len, &B.elf);
    ch_elf *E = &B.elf;
    if (B.code_pointers && B.tvect_pointers)
        for (size_t k = 0; k < B.tvect_pointers->count; k++) {
            const char *nm = B.tvect_pointers->items[k].string;
            int found = 0;
            for (size_t i = 0; i < E->nsym && !found; i++)
                found = E->sym[i].type == CH_STT_FUNC && E->sym[i].shndx != 0 && strcmp(E->sym[i].name, nm) == 0;
            if (!found)
                EF_DIE("tvect_pointers: '%s' is not a function defined in the object", nm);
        }

    /* 1. sec 0 (code = .text) and sec 1 (data) */
    const ch_shdr *text = ch_elf_section(E, ".text");
    ch_buf_init(&B.code);
    trk_add(&B.code, TRK_BUF);
    if (text)
        ch_buf_put(&B.code, text->bytes, text->size);
    ch_buf_align(&B.code, 16);

    strlist unknown_alloc = {0};
    trk_add(&unknown_alloc.v, TRK_PTRPTR);
    for (int i = 0; i < E->nsh; i++) {
        const ch_shdr *s = &E->sh[i];
        if (!(s->flags & CH_SHF_ALLOC) || s->size == 0)
            continue;
        int known = strcmp(s->name, ".text") == 0 || strcmp(s->name, ".eh_frame") == 0;
        for (size_t k = 0; k < N_SEC1; k++)
            known |= strcmp(s->name, SEC1_NAMES[k]) == 0;
        if (!known)
            sl_add(&unknown_alloc, s->name);
    }
    if (unknown_alloc.n) {
        qsort(unknown_alloc.v, unknown_alloc.n, sizeof *unknown_alloc.v, cmp_str);
        fprintf(stderr, "elf2pef: Unsupported allocated ELF section(s)");
        for (size_t k = 0; k < unknown_alloc.n; k++)
            fprintf(stderr, " %s", unknown_alloc.v[k]);
        EF_DIE("; elf2pef only lays out .text and .rodata, .rodata.str1.4, .rodata.str1.1, .data, .bss");
    }

    ch_buf_init(&B.sec1);
    trk_add(&B.sec1, TRK_BUF);
    B.sec1_map = (long *)ch_xmalloc((size_t)E->nsh * sizeof *B.sec1_map);
    trk_add(B.sec1_map, TRK_FREE);
    for (int i = 0; i < E->nsh; i++)
        B.sec1_map[i] = -1;
    for (size_t k = 0; k < N_SEC1; k++) {
        const ch_shdr *s = ch_elf_section(E, SEC1_NAMES[k]);
        if (s && s->size > 0) {
            ch_buf_align(&B.sec1, 16);
            B.sec1_map[s->idx] = (long)B.sec1.len;
            ch_buf_put(&B.sec1, s->bytes, s->size);
        }
    }
    ch_buf_align(&B.sec1, 16);

    /* undefined symbols referenced by relocations, in first-use order */
    strlist used_undef = {0};
    trk_add(&used_undef.v, TRK_PTRPTR);
    for (int g = 0; g < E->nrel; g++)
        for (size_t k = 0; k < E->rel[g].n; k++) {
            const ch_sym *y = &E->sym[E->rel[g].r[k].sym];
            if (y->shndx == 0 && y->name[0] && sl_find(&used_undef, y->name) < 0)
                sl_add(&used_undef, y->name);
        }
    strlist unmapped = {0};
    trk_add(&unmapped.v, TRK_PTRPTR);
    for (size_t k = 0; k < used_undef.n; k++)
        if (!imp_lib(imports, reexports, used_undef.v[k]))
            sl_add(&unmapped, used_undef.v[k]);
    if (unmapped.n) {
        fprintf(stderr, "elf2pef: Unmapped undefined symbol(s)");
        for (size_t k = 0; k < unmapped.n; k++)
            fprintf(stderr, " %s", unmapped.v[k]);
        EF_DIE(": add each to the manifest \"imports\" with its D11E4 CFM library, or remove the reference "
               "from the source");
    }
    /* re-exports (C99-only key): each joins the imports after the referenced ones, in manifest order */
    strlist all_imp = {0};
    trk_add(&all_imp.v, TRK_PTRPTR);
    for (size_t k = 0; k < used_undef.n; k++)
        sl_add(&all_imp, used_undef.v[k]);
    if (reexports) {
        if (reexports->type != CJ_OBJECT)
            EF_DIE("manifest \"reexports\" must be an object of symbol -> library");
        for (size_t k = 0; k < reexports->count; k++) {
            const char *rn = reexports->keys[k], *rl = cj_str(&reexports->items[k]);
            if (!rl || !rl[0])
                EF_DIE("reexports['%s'] must name a library", rn);
            if (list_contains(exports, rn))
                EF_DIE("%s is both exported and re-exported", rn);
            const char *il = map_lookup(imports, rn);
            if (il && strcmp(il, rl) != 0)
                EF_DIE("%s: imported from %s but re-exported from %s", rn, il, rl);
            if (sl_find(&all_imp, rn) < 0)
                sl_add(&all_imp, rn);
        }
    }
    /* libraries sorted by name; symbols of a library in first-use order */
    strlist libs = {0};
    trk_add(&libs.v, TRK_PTRPTR);
    for (size_t k = 0; k < all_imp.n; k++) {
        const char *lib = imp_lib(imports, reexports, all_imp.v[k]);
        if (sl_find(&libs, lib) < 0)
            sl_add(&libs, lib);
    }
    if (libs.n > 1)
        qsort(libs.v, libs.n, sizeof *libs.v, cmp_str);
    impsym *imp = (impsym *)ch_xmalloc((all_imp.n + 1) * sizeof *imp);
    uint32_t *lib_first = (uint32_t *)ch_xmalloc((libs.n + 1) * sizeof *lib_first);
    uint32_t *lib_count = (uint32_t *)ch_xmalloc((libs.n + 1) * sizeof *lib_count);
    trk_add(imp, TRK_FREE);
    trk_add(lib_first, TRK_FREE);
    trk_add(lib_count, TRK_FREE);
    size_t nimp = 0;
    for (size_t l = 0; l < libs.n; l++) {
        lib_first[l] = (uint32_t)nimp;
        for (size_t k = 0; k < all_imp.n; k++)
            if (strcmp(imp_lib(imports, reexports, all_imp.v[k]), libs.v[l]) == 0) {
                imp[nimp].name = all_imp.v[k];
                imp[nimp].lib = libs.v[l];
                nimp++;
            }
        lib_count[l] = (uint32_t)nimp - lib_first[l];
    }

    /* TOC: import slots at toc_base */
    B.toc_base = (uint32_t)B.sec1.len;
    uint32_t *imp_slot = (uint32_t *)ch_xmalloc((nimp + 1) * sizeof *imp_slot);
    trk_add(imp_slot, TRK_FREE);
    for (size_t k = 0; k < nimp; k++) {
        imp_slot[k] = (uint32_t)B.sec1.len;
        ch_buf_u32(&B.sec1, 0);
    }

    /* import glue stubs in sec 0 */
    if (stack_words && stack_words->type == CJ_OBJECT)
        for (size_t k = 0; k < stack_words->count; k++) {
            const cj_value *v = &stack_words->items[k];
            int ok = (v->type == CJ_NUMBER && v->is_integer && v->number >= 1 && v->number <= 8) || v->type == CJ_TRUE;
            if (!ok)
                EF_DIE("import_stack_words['%s'] must be 1..8", stack_words->keys[k]);
        }
    long *imp_glue = (long *)ch_xmalloc((nimp + 1) * sizeof *imp_glue);
    trk_add(imp_glue, TRK_FREE);
    for (size_t k = 0; k < nimp; k++) {
        imp_glue[k] = -1;
        if (list_contains(data_imports, imp[k].name) || sl_find(&used_undef, imp[k].name) < 0)
            continue;                                   /* data import, or re-exported only: no glue */
        uint32_t disp = imp_slot[k] - B.toc_base;
        imp_glue[k] = (long)B.code.len;
        const cj_value *sw = cj_get(stack_words, imp[k].name);
        unsigned words = 0;
        if (sw)
            words = sw->type == CJ_TRUE ? 1u : (unsigned)sw->number;
        if (words) {
            ch_buf_u32(&B.code, 0x7C0802A6u);
            ch_buf_u32(&B.code, 0x9421FFA0u);
            ch_buf_u32(&B.code, 0x90010058u);
            for (unsigned i = 0; i < words; i++) {
                ch_buf_u32(&B.code, 0x81610000u | (96u + 8u + 4u * i));
                ch_buf_u32(&B.code, 0x91610000u | (56u + 4u * i));
            }
            const uint32_t tail[] = {0x81820000u | (disp & 0xFFFFu), 0x90410014u, 0x800C0000u, 0x804C0004u,
                                     0x7C0903A6u, 0x4E800421u, 0x80410014u, 0x80010058u, 0x38210060u,
                                     0x7C0803A6u, 0x4E800020u};
            for (size_t i = 0; i < sizeof tail / sizeof tail[0]; i++)
                ch_buf_u32(&B.code, tail[i]);
            continue;
        }
        const uint32_t stub[14] = {0x7C0802A6u, 0x9421FFC0u, 0x90010038u, 0x81820000u | (disp & 0xFFFFu),
                                   0x90410014u, 0x800C0000u, 0x804C0004u, 0x7C0903A6u, 0x4E800421u,
                                   0x80410014u, 0x80010038u, 0x38210040u, 0x7C0803A6u, 0x4E800020u};
        for (int i = 0; i < 14; i++)
            ch_buf_u32(&B.code, stub[i]);
    }
    ch_buf_align(&B.code, 16);

    const cj_value *ca_key = cj_get(cfg, "code_addresses");
    const int code_addresses = ca_key && ca_key->type == CJ_TRUE;
    const uint32_t code_words = (uint32_t)B.sec1.len;   /* "code_addresses" words follow the import slots */
    size_t ncode = 0;

    /* .text relocations */
    if (!text)
        EF_DIE("ELF has no .text section");
    B.text_idx = text->idx;
    unsigned toc_ha = 0, toc_lo = 0;
    const ch_relgroup *trel = ch_elf_relas(E, ".text");
    for (size_t k = 0; trel && k < trel->n; k++) {
        const ch_rela *r = &trel->r[k];
        const ch_sym *y = &E->sym[r->sym];
        long gi = -1, si = -1;
        for (size_t i = 0; i < nimp; i++)
            if (strcmp(imp[i].name, y->name) == 0) {
                si = (long)i;
                gi = imp_glue[i];
                break;
            }
        if (r->type == 10 && y->shndx == 0 && gi >= 0) {                 /* R_PPC_REL24 -> glue */
            uint32_t pc = r->offset;
            uint32_t delta = ((uint32_t)gi - pc) & 0x03FFFFFCu;
            wr32(&B.code, pc, (rd32(&B.code, pc) & 0xFC000003u) | delta);
        } else if (r->type == 10 && y->shndx == B.text_idx) {             /* intra-module REL24 */
            uint32_t pc = r->offset;
            uint32_t tgt = y->value + (uint32_t)r->addend;
            uint32_t delta = (tgt - pc) & 0x03FFFFFCu;
            wr32(&B.code, pc, (rd32(&B.code, pc) & 0xFC000003u) | delta);
        } else if ((r->type == 4 || r->type == 6) && y->shndx == 0 && list_contains(data_imports, y->name)) {
            uint32_t pc = r->offset - 2;
            uint32_t w = rd32(&B.code, pc);
            int32_t addend = r->addend;
            if (addend < -0x8000 || addend > 0x7FFF)
                EF_DIE("data import %s: addend %d out of 16-bit range", y->name, (int)addend);
            if (r->type == 6) {
                if ((w >> 26) != 15 || ((w >> 16) & 0x1Fu) != 0)
                    EF_DIE("R_PPC_ADDR16_HA at .text+%#x is not 'lis' (%#010x)", (unsigned)pc, (unsigned)w);
                uint32_t rD = (w >> 21) & 0x1Fu;
                if (si < 0)
                    EF_DIE("internal: data import %s has no TOC slot", y->name);
                uint32_t slot = imp_slot[si] - B.toc_base;
                wr32(&B.code, pc, (32u << 26) | (rD << 21) | (2u << 16) | (slot & 0xFFFFu));
                toc_ha++;
            } else {
                wr32(&B.code, pc, (w & 0xFFFF0000u) | ((uint32_t)addend & 0xFFFFu));
                toc_lo++;
            }
        } else if (code_addresses && (r->type == 4 || r->type == 6) && y->shndx == B.text_idx) {
            uint32_t pc = r->offset - 2;
            uint32_t w = rd32(&B.code, pc);
            uint32_t target = y->value + (uint32_t)r->addend;
            size_t word = 0;
            while (word < ncode && rd32(&B.sec1, code_words + 4 * word) != target)
                word++;
            if (word == ncode) {
                ch_buf_u32(&B.sec1, target);
                ncode++;
            }
            uint32_t disp = code_words + 4 * (uint32_t)word - B.toc_base;
            if (disp > 0x7FFFu)
                EF_DIE("code address word of .text+%#x is beyond the TOC's 16-bit reach", (unsigned)target);
            if (r->type == 6) {
                if ((w >> 26) != 15 || ((w >> 16) & 0x1Fu) != 0)
                    EF_DIE("R_PPC_ADDR16_HA at .text+%#x is not 'lis' (%#010x)", (unsigned)pc, (unsigned)w);
                wr32(&B.code, pc, (32u << 26) | (w & 0x03E00000u) | (2u << 16) | disp);
            } else {
                /* The lis that loaded the register must be the one of the same target, or the pair would
                 * read the word of another function. */
                uint32_t rA = (w >> 16) & 0x1Fu;
                int paired = 0;
                if ((w >> 26) != 14 || rA == 0)
                    EF_DIE("R_PPC_ADDR16_LO at .text+%#x is not 'addi' (%#010x)", (unsigned)pc, (unsigned)w);
                for (uint32_t back = pc; back >= 4 && !paired;) {
                    back -= 4;
                    uint32_t v = rd32(&B.code, back);
                    if ((v & 0xFFFF0000u) == ((32u << 26) | (rA << 21) | (2u << 16))) {
                        if ((v & 0xFFFFu) != disp)
                            break;
                        paired = 1;
                    } else if (v == 0x4E800020u) {
                        break;
                    }
                }
                if (!paired)
                    EF_DIE("R_PPC_ADDR16_LO at .text+%#x has no 'lis' of the same function address before it",
                           (unsigned)pc);
                wr32(&B.code, pc, w & 0xFFFF0000u);
            }
        } else if ((r->type == 4 || r->type == 6) && y->shndx < E->nsh && B.sec1_map[y->shndx] >= 0) {
            uint32_t pc = r->offset - 2;
            uint32_t w = rd32(&B.code, pc);
            int64_t target = (int64_t)B.sec1_map[y->shndx] + y->value + r->addend;
            int64_t delta = target - (int64_t)B.toc_base;
            if (delta < -0x80000000LL || delta > 0x7FFFFFFFLL)
                EF_DIE("TOC delta %lld out of 32-bit range for %s", (long long)delta, y->name);
            if (r->type == 6) {
                if ((w >> 26) != 15 || ((w >> 16) & 0x1Fu) != 0)
                    EF_DIE("R_PPC_ADDR16_HA at .text+%#x is not 'lis' (%#010x)", (unsigned)pc, (unsigned)w);
                uint32_t rD = (w >> 21) & 0x1Fu;
                uint32_t ha = (uint32_t)(floor_shr16(delta + 0x8000) & 0xFFFF);
                wr32(&B.code, pc, ha == 0 ? (0x60400000u | (rD << 16)) : ((15u << 26) | (rD << 21) | (2u << 16) | ha));
                toc_ha++;
            } else {
                wr32(&B.code, pc, (w & 0xFFFF0000u) | ((uint32_t)delta & 0xFFFFu));
                toc_lo++;
            }
        } else if (B.code_pointers && (r->type == 4 || r->type == 6) && y->shndx == B.text_idx) {
            /* the address of a function of this fragment: load the plain code address from a data slot (see build) */
            uint32_t fofs = y->value + (uint32_t)r->addend, pc = r->offset - 2, w = rd32(&B.code, pc);
            size_t si2;
            for (si2 = 0; si2 < B.ncslot && B.cslot_fofs[si2] != fofs; si2++) {
            }
            if (si2 == B.ncslot) {
                int isfn = 0;
                for (size_t i = 0; i < E->nsym && !isfn; i++)
                    if (E->sym[i].shndx == B.text_idx && E->sym[i].type == CH_STT_FUNC && E->sym[i].value == fofs)
                        isfn = 1;
                if (!isfn)
                    EF_DIE("code address .text+%#x at .text+%#x is not the start of a function", (unsigned)fofs, (unsigned)pc);
                ch_buf_align(&B.sec1, 4);
                B.cslot_fofs = (uint32_t *)ch_xrealloc(B.cslot_fofs, (B.ncslot + 1) * sizeof *B.cslot_fofs);
                B.cslot_off = (uint32_t *)ch_xrealloc(B.cslot_off, (B.ncslot + 1) * sizeof *B.cslot_off);
                B.cslot_fofs[B.ncslot] = fofs;
                B.cslot_off[B.ncslot] = (uint32_t)B.sec1.len;
                B.ncslot++;
                ch_buf_u32(&B.sec1, fofs);
            }
            int64_t delta = (int64_t)B.cslot_off[si2] - (int64_t)B.toc_base;
            if (r->type == 6) {
                if ((w >> 26) != 15 || ((w >> 16) & 0x1Fu) != 0)
                    EF_DIE("R_PPC_ADDR16_HA at .text+%#x is not 'lis' (%#010x)", (unsigned)pc, (unsigned)w);
                uint32_t rD = (w >> 21) & 0x1Fu;
                uint32_t ha = (uint32_t)(floor_shr16(delta + 0x8000) & 0xFFFF);
                wr32(&B.code, pc, ha == 0 ? (0x60400000u | (rD << 16)) : ((15u << 26) | (rD << 21) | (2u << 16) | ha));
                toc_ha++;
            } else {
                if ((w >> 26) != 14)
                    EF_DIE("code address low half at .text+%#x is not 'addi' (%#010x): only lis/addi pairs are supported", (unsigned)pc, (unsigned)w);
                wr32(&B.code, pc, (32u << 26) | (w & 0x03FF0000u) | ((uint32_t)delta & 0xFFFFu));   /* lwz rD,lo(rA) */
                toc_lo++;
            }
        } else {
            EF_DIE("Unsupported .text relocation type %u against %s (shndx %u) at .text+%#x", (unsigned)r->type,
                   y->name[0] ? y->name : "<section>", (unsigned)y->shndx, (unsigned)r->offset);
        }
    }
    {
        strlist bad = {0};
        const size_t bmark = g_ntrk;
        trk_add(&bad.v, TRK_PTRPTR);
        for (int g = 0; g < E->nrel; g++) {
            const char *t = E->rel[g].target;
            int ok = strcmp(t, ".text") == 0 || strcmp(t, ".eh_frame") == 0;
            for (size_t k = 0; k < N_SEC1; k++)
                ok |= strcmp(t, SEC1_NAMES[k]) == 0;
            if (!ok)
                sl_add(&bad, t);
        }
        if (bad.n) {
            qsort(bad.v, bad.n, sizeof *bad.v, cmp_str);
            fprintf(stderr, "elf2pef: Relocations against unsupported section(s)");
            for (size_t k = 0; k < bad.n; k++)
                fprintf(stderr, " %s", bad.v[k]);
            EF_DIE("%s", "");
        }
        trk_release(bmark);
    }

    /* exports: global defined symbols, the last one of a name winning (Python dict) */
    size_t nexp = 0;
    struct exp_entry { const char *name; uint32_t sclass, sidx, soff; } *ex =
        (struct exp_entry *)ch_xmalloc(((exports ? exports->count : 0) + (reexports ? reexports->count : 0)) * sizeof *ex + 1);
    trk_add(ex, TRK_FREE);
    uint32_t *tvects = NULL;
    size_t ntvects = 0;
    trk_add(&tvects, TRK_PTRPTR);
#define ADD_TVECT(off) do { tvects = (uint32_t *)ch_xrealloc(tvects, (ntvects + 1) * sizeof *tvects); \
                            tvects[ntvects++] = (off); } while (0)
    for (size_t e = 0; exports && e < exports->count; e++) {
        if (exports->items[e].type != CJ_STRING)
            EF_DIE("manifest \"exports\" must be a list of names");
        const char *en = exports->items[e].string;
        const ch_sym *s = NULL;
        for (size_t k = 0; k < E->nsym; k++)
            if (E->sym[k].bind == CH_STB_GLOBAL && E->sym[k].shndx != 0 && strcmp(E->sym[k].name, en) == 0)
                s = &E->sym[k];
        if (!s)
            continue;
        if (s->shndx == B.text_idx) {
            uint32_t tv;
            emit_tvect(&B, s, &tv);
            ADD_TVECT(tv);
            sm_set(&B.exported_tvect, s->name, tv);
            ex[nexp].name = en; ex[nexp].sclass = CH_PEF_TVECT_SYMBOL; ex[nexp].sidx = 1; ex[nexp].soff = tv;
        } else {
            long base = (s->shndx < E->nsh && B.sec1_map[s->shndx] >= 0) ? B.sec1_map[s->shndx] : 0;
            ex[nexp].name = en; ex[nexp].sclass = CH_PEF_DATA_SYMBOL; ex[nexp].sidx = 1;
            ex[nexp].soff = (uint32_t)base + s->value;
        }
        nexp++;
    }
    for (size_t k = 0; reexports && k < reexports->count; k++) {        /* re-exported imports */
        uint32_t idx = 0;
        for (size_t i = 0; i < nimp; i++)
            if (strcmp(imp[i].name, reexports->keys[k]) == 0) {
                idx = (uint32_t)i;
                break;
            }
        ex[nexp].name = reexports->keys[k]; ex[nexp].sclass = CH_PEF_TVECT_SYMBOL; ex[nexp].sidx = 0xFFFDu;
        ex[nexp].soff = idx;
        nexp++;
    }

    /* main / init / term entry points */
    int32_t entry_sec[3] = {-1, -1, -1};
    uint32_t entry_off[3] = {0, 0, 0};
    static const char *const kinds[3] = {"main", "init", "term"};
    for (int k = 0; k < 3; k++) {
        const char *fn = cj_str(cj_get(cfg, kinds[k]));
        if (!fn || !fn[0])
            continue;
        const ch_sym *s = NULL;
        for (size_t i = 0; i < E->nsym; i++)
            if (E->sym[i].bind == CH_STB_GLOBAL && E->sym[i].shndx != 0 && strcmp(E->sym[i].name, fn) == 0)
                s = &E->sym[i];
        if (!s || s->shndx != B.text_idx)
            continue;
        int64_t *tv = sm_get(&B.exported_tvect, fn);
        if (tv) {
            entry_sec[k] = 1;
            entry_off[k] = (uint32_t)*tv;
        } else {
            uint32_t off;
            emit_tvect(&B, s, &off);
            ADD_TVECT(off);
            sm_set(&B.exported_tvect, s->name, off);
            entry_sec[k] = 1;
            entry_off[k] = off;
        }
    }
    ch_buf_align(&B.sec1, 16);
    ch_buf_align(&B.code, 16);

    /* R_PPC_ADDR32 in .rodata/.data: pointers to TVects or data, each a RelocBySectD */
    uint32_t *dptr = NULL;
    size_t ndptr = 0;
    trk_add(&dptr, TRK_PTRPTR);
    for (size_t sk = 0; sk < N_SEC1; sk++) {
        const ch_shdr *s = ch_elf_section(E, SEC1_NAMES[sk]);
        const ch_relgroup *g = ch_elf_relas(E, SEC1_NAMES[sk]);
        if (!s || !g)
            continue;
        if (B.sec1_map[s->idx] < 0)
            EF_DIE("relocations against empty section %s", SEC1_NAMES[sk]);
        uint32_t base_off = (uint32_t)B.sec1_map[s->idx];
        for (size_t k = 0; k < g->n; k++) {
            const ch_rela *r = &g->r[k];
            if (r->type != 1)
                EF_DIE("Unsupported relocation type %u in %s+%#x", (unsigned)r->type, SEC1_NAMES[sk],
                       (unsigned)r->offset);
            const ch_sym *y = &E->sym[r->sym];
            uint32_t patch = base_off + r->offset;
            uint32_t target;
            int64_t *tv = sm_get(&B.exported_tvect, y->name);
            if (tv) {
                target = (uint32_t)*tv + (uint32_t)r->addend;
            } else if (y->shndx == B.text_idx) {
                uint32_t fofs = y->value + (uint32_t)r->addend;
                const ch_sym *f = NULL;
                for (size_t i = 0; i < E->nsym && !f; i++)
                    if (E->sym[i].shndx == B.text_idx && E->sym[i].type == CH_STT_FUNC && E->sym[i].value == fofs &&
                        E->sym[i].name[0])
                        f = &E->sym[i];
                if (!f)
                    EF_DIE("R_PPC_ADDR32 in %s+%#x targets .text+%#x, which is not the start of a function",
                           SEC1_NAMES[sk], (unsigned)r->offset, (unsigned)fofs);
                int64_t *ftv = sm_get(&B.exported_tvect, f->name);
                int want_tv = 0;   /* any name of this address (aliases) listed in tvect_pointers */
                if (B.code_pointers && !ftv)
                    for (size_t i = 0; i < E->nsym && !want_tv; i++)
                        want_tv = E->sym[i].shndx == B.text_idx && E->sym[i].type == CH_STT_FUNC &&
                                  E->sym[i].value == fofs && E->sym[i].name[0] && list_contains(B.tvect_pointers, E->sym[i].name);
                if (B.code_pointers && !ftv && !want_tv) {
                    target = f->value;                                   /* plain code address, RelocBySectC */
                    wr32(&B.sec1, patch, target);
                    B.cptr = (uint32_t *)ch_xrealloc(B.cptr, (B.ncptr + 1) * sizeof *B.cptr);
                    B.cptr[B.ncptr++] = patch;
                    continue;
                }
                if (ftv) {
                    target = (uint32_t)*ftv;
                } else {
                    emit_tvect(&B, f, &target);
                    ADD_TVECT(target);
                    sm_set(&B.exported_tvect, f->name, target);
                }
            } else if (y->shndx < E->nsh && B.sec1_map[y->shndx] >= 0) {
                target = (uint32_t)B.sec1_map[y->shndx] + y->value + (uint32_t)r->addend;
            } else {
                EF_DIE("Unsupported R_PPC_ADDR32 target '%s' in %s", y->name, SEC1_NAMES[sk]);
            }
            wr32(&B.sec1, patch, target);
            dptr = (uint32_t *)ch_xrealloc(dptr, (ndptr + 1) * sizeof *dptr);
            dptr[ndptr++] = patch;
        }
    }

    /* 2. loader section */
    strtab st;
    memset(&st, 0, sizeof st);
    trk_add(&st.tbl, TRK_BUF);
    trk_add(&st.cache.name, TRK_PTRPTR);
    trk_add(&st.cache.val, TRK_PTRPTR);
    ch_buf libtbl, symtbl, relocs, relhdr;
    ch_buf_init(&libtbl);
    trk_add(&libtbl, TRK_BUF);
    ch_buf_init(&symtbl);
    trk_add(&symtbl, TRK_BUF);
    ch_buf_init(&relocs);
    trk_add(&relocs, TRK_BUF);
    ch_buf_init(&relhdr);
    trk_add(&relhdr, TRK_BUF);
    for (size_t l = 0; l < libs.n; l++) {
        ch_buf_u32(&libtbl, add_str(&st, libs.v[l]));
        ch_buf_u32(&libtbl, 0);
        ch_buf_u32(&libtbl, 0);
        ch_buf_u32(&libtbl, lib_count[l]);
        ch_buf_u32(&libtbl, lib_first[l]);
        ch_buf_u32(&libtbl, 0);   /* options B, reservedA B, reservedB H */
    }
    for (size_t k = 0; k < nimp; k++) {
        uint32_t w;
        const char *as = cj_str(cj_get(import_names, imp[k].name));
        unsigned sclass = as && list_contains(data_imports, imp[k].name) ? CH_PEF_DATA_SYMBOL : CH_PEF_TVECT_SYMBOL;
        if (ch_pef_enc_symbol(sclass, add_str(&st, as ? as : imp[k].name), &w) != 0)
            EF_DIE("loader string table too large for import %s (24-bit name offset)", imp[k].name);
        ch_buf_u32(&symtbl, w);
    }

    uint32_t *sorted = (uint32_t *)ch_xmalloc((ndptr + 1) * sizeof *sorted);
    trk_add(sorted, TRK_FREE);
    if (ndptr)
        memcpy(sorted, dptr, ndptr * sizeof *sorted);
    qsort(sorted, ndptr, sizeof *sorted, cmp_u32);
    for (size_t k = 0; k < ndptr; k++) {
        uint16_t sp[2];
        if (ch_pef_enc_set_position(sorted[k], sp) != 0)
            EF_DIE("data pointer at offset %#x is beyond RelocSetPosition's 26 bits", (unsigned)sorted[k]);
        ch_buf_u16(&relocs, sp[0]);
        ch_buf_u16(&relocs, sp[1]);
        ch_buf_u16(&relocs, 0x4200u);
    }
    for (size_t k = 0; k < B.ncptr + B.ncslot; k++) {
        uint16_t sp[2];
        uint32_t at = k < B.ncptr ? B.cptr[k] : B.cslot_off[k - B.ncptr];
        if (ch_pef_enc_set_position(at, sp) != 0)
            EF_DIE("code pointer at offset %#x is beyond RelocSetPosition's 26 bits", (unsigned)at);
        ch_buf_u16(&relocs, sp[0]);
        ch_buf_u16(&relocs, sp[1]);
        ch_buf_u16(&relocs, 0x4000u);
    }
    if (nimp || ntvects || ncode) {
        uint16_t sp[2];
        if (ch_pef_enc_set_position(B.toc_base, sp) != 0)
            EF_DIE("TOC at offset %#x is beyond RelocSetPosition's 26 bits", (unsigned)B.toc_base);
        ch_buf_u16(&relocs, sp[0]);
        ch_buf_u16(&relocs, sp[1]);
        for (size_t done = 0; done < nimp; done += 512) {      /* RelocImportRun: 9-bit run length */
            size_t run = nimp - done < 512 ? nimp - done : 512;
            ch_buf_u16(&relocs, (uint16_t)(0x4A00u | ((uint32_t)(run - 1) & 0x1FFu)));
        }
        for (size_t done = 0; done < ncode; done += 512) {     /* RelocBySectC: the code address words */
            size_t run = ncode - done < 512 ? ncode - done : 512;
            ch_buf_u16(&relocs, (uint16_t)(0x4000u | ((uint32_t)(run - 1) & 0x1FFu)));
        }
        /* The internal TVects start at a 16-byte boundary, so they need not follow the others. */
        uint32_t at = B.toc_base + 4u * (uint32_t)(nimp + ncode);
        for (size_t k = 0; k < ntvects; k++) {
            if (tvects[k] != at) {
                if (ch_pef_enc_set_position(tvects[k], sp) != 0)
                    EF_DIE("TVect at offset %#x is beyond RelocSetPosition's 26 bits", (unsigned)tvects[k]);
                ch_buf_u16(&relocs, sp[0]);
                ch_buf_u16(&relocs, sp[1]);
            }
            ch_buf_u16(&relocs, 0x4000u);
            ch_buf_u16(&relocs, 0x4200u);
            at = tvects[k] + 8u;
        }
    }
    check_relocations(&B, &relocs, imp_slot, nimp, tvects, ntvects, code_words, ncode);
    if (relocs.len) {
        ch_buf_u16(&relhdr, 1);
        ch_buf_u16(&relhdr, 0);
        ch_buf_u32(&relhdr, (uint32_t)(relocs.len / 2));
        ch_buf_u32(&relhdr, 0);
    }

    /* export hash table */
    unsigned hash_pow = 0;
    while (((size_t)1 << hash_pow) < (nexp ? nexp : 1))
        hash_pow++;
    size_t nslots = (size_t)1 << hash_pow;
    ch_buf slots, keys, esyms;
    ch_buf_init(&slots);
    trk_add(&slots, TRK_BUF);
    ch_buf_init(&keys);
    trk_add(&keys, TRK_BUF);
    ch_buf_init(&esyms);
    trk_add(&esyms, TRK_BUF);
    uint32_t cur = 0;
    for (size_t slot = 0; slot < nslots; slot++) {
        uint32_t cnt = 0;
        for (size_t e = 0; e < nexp; e++)
            if (ch_pef_hash_index(ch_pef_hash_word((const uint8_t *)ex[e].name, strlen(ex[e].name)), hash_pow) == slot)
                cnt++;
        uint32_t sw;
        if (ch_pef_enc_hash_slot(cnt, cur, &sw) != 0)
            EF_DIE("export hash slot does not fit (chain %u, first export %u)", (unsigned)cnt, (unsigned)cur);
        ch_buf_u32(&slots, sw);
        for (size_t e = 0; e < nexp; e++) {
            uint32_t hw = ch_pef_hash_word((const uint8_t *)ex[e].name, strlen(ex[e].name));
            if (ch_pef_hash_index(hw, hash_pow) != slot)
                continue;
            uint32_t noff = add_str(&st, ex[e].name);
            ch_buf_u32(&keys, hw);
            uint32_t w;
            if (ch_pef_enc_symbol(ex[e].sclass, noff, &w) != 0)
                EF_DIE("loader string table too large for export %s (24-bit name offset)", ex[e].name);
            ch_buf_u32(&esyms, w);
            ch_buf_u32(&esyms, ex[e].soff);
            ch_buf_u16(&esyms, (uint16_t)ex[e].sidx);
            cur++;
        }
    }

    uint32_t reloc_hdr_off = CH_PEF_LOADER_HEADER_SIZE + (uint32_t)libtbl.len + (uint32_t)symtbl.len;
    uint32_t reloc_inst_off = reloc_hdr_off + (uint32_t)relhdr.len;
    uint32_t str_off = reloc_inst_off + (uint32_t)relocs.len;
    while ((str_off + st.tbl.len) % 4)
        ch_buf_u8(&st.tbl, 0);
    uint32_t hash_off = str_off + (uint32_t)st.tbl.len;

    ch_buf loader;
    ch_buf_init(&loader);
    trk_add(&loader, TRK_BUF);
    for (int k = 0; k < 3; k++) {
        ch_buf_u32(&loader, (uint32_t)entry_sec[k]);
        ch_buf_u32(&loader, entry_off[k]);
    }
    ch_buf_u32(&loader, (uint32_t)libs.n);
    ch_buf_u32(&loader, (uint32_t)nimp);
    ch_buf_u32(&loader, relocs.len ? 1u : 0u);
    ch_buf_u32(&loader, reloc_inst_off);
    ch_buf_u32(&loader, str_off);
    ch_buf_u32(&loader, hash_off);
    ch_buf_u32(&loader, hash_pow);
    ch_buf_u32(&loader, (uint32_t)nexp);
    ch_buf_put(&loader, libtbl.p, libtbl.len);
    ch_buf_put(&loader, symtbl.p, symtbl.len);
    ch_buf_put(&loader, relhdr.p, relhdr.len);
    ch_buf_put(&loader, relocs.p, relocs.len);
    ch_buf_put(&loader, st.tbl.p, st.tbl.len);
    ch_buf_put(&loader, slots.p, slots.len);
    ch_buf_put(&loader, keys.p, keys.len);
    ch_buf_put(&loader, esyms.p, esyms.len);
    ch_buf_align(&loader, 16);

    /* 3. container: 40-byte header + 3 x 28-byte section headers, padded to 128 */
    uint32_t sec0_off = 128, sec1_off = sec0_off + (uint32_t)B.code.len, sec2_off = sec1_off + (uint32_t)B.sec1.len;
    const char *sde = getenv("SOURCE_DATE_EPOCH");
    unsigned long long now = sde && *sde ? strtoull(sde, NULL, 10) : (unsigned long long)time(NULL);
    uint32_t stamp = (uint32_t)(now + CH_PEF_MAC_EPOCH_OFFSET);
    ch_buf pef;
    ch_buf_init(&pef);
    trk_add(&pef, TRK_BUF);
    ch_buf_put(&pef, "Joy!peffpwpc", 12);
    ch_buf_u32(&pef, 1);
    ch_buf_u32(&pef, stamp);
    ch_buf_u32(&pef, 0);
    ch_buf_u32(&pef, 0);
    ch_buf_u32(&pef, 0);
    ch_buf_u16(&pef, 3);
    ch_buf_u16(&pef, 2);
    ch_buf_u32(&pef, 0);
    const uint32_t lens[3] = {(uint32_t)B.code.len, (uint32_t)B.sec1.len, (uint32_t)loader.len};
    const uint32_t offs[3] = {sec0_off, sec1_off, sec2_off};
    const uint8_t kind[3] = {0, 1, 4}, share[3] = {4, 1, 4};
    for (int k = 0; k < 3; k++) {
        ch_buf_u32(&pef, 0xFFFFFFFFu);
        ch_buf_u32(&pef, 0);
        ch_buf_u32(&pef, lens[k]);
        ch_buf_u32(&pef, lens[k]);
        ch_buf_u32(&pef, lens[k]);
        ch_buf_u32(&pef, offs[k]);
        ch_buf_u8(&pef, kind[k]);
        ch_buf_u8(&pef, share[k]);
        ch_buf_u8(&pef, 4);
        ch_buf_u8(&pef, 0);
    }
    ch_buf_zero(&pef, sec0_off - pef.len);
    ch_buf_put(&pef, B.code.p, B.code.len);
    ch_buf_put(&pef, B.sec1.p, B.sec1.len);
    ch_buf_put(&pef, loader.p, loader.len);
    if (ch_write_file(out_path, pef.p, pef.len) != 0)
        EF_DIE("cannot write %s", out_path);

    verify_result vr;
    memset(&vr, 0, sizeof vr);
    if (!exports || exports->type != CJ_ARRAY)
        EF_DIE("manifest \"exports\" must be a list");
    verify_pef(&pef, exports, &vr);
    char re_note[64] = "";
    if (reexports)
        snprintf(re_note, sizeof re_note, " | %lu/%lu re-exports verified",
                 (unsigned long)verify_reexports(&pef, reexports), (unsigned long)reexports->count);
    printf("[PEF PASS] %s: %s B (code=%u B, data=%u B, loader=%u B) | %u imp libs (%u syms) | %lu data-ptr, "
           "%uHA/%uLO TOC relocs | %lu/%lu hash-verified exports | %lu CFM entry thunks%s%s\n",
           ch_basename(out_path), ch_thousands(pef.len), (unsigned)vr.sec_size[0], (unsigned)vr.sec_size[1],
           (unsigned)vr.sec_size[2], (unsigned)vr.imp_libs, (unsigned)vr.imp_syms, (unsigned long)ndptr, toc_ha, toc_lo,
           (unsigned long)vr.exports_verified, (unsigned long)exports->count, (unsigned long)vr.cfm_thunks,
           vr.abi_checked ? " | 64B mema ABI PASS" : "", re_note);
    trk_release(mark); /* success path; main's own registrations outlive this frame */
}

int main(int argc, char **argv)
{
    const size_t mark = g_ntrk;
    ch_set_progname("elf2pef");
    if (argc != 2) {
        fprintf(stderr, "usage: elf2pef <manifest.json>\n");
        return 2;
    }
    char *cfg_path = ch_abspath(argv[1]);
    trk_add(cfg_path, TRK_FREE);
    ch_buf text;
    ch_buf_init(&text);
    trk_add(&text, TRK_BUF);
    if (ch_read_file(cfg_path, &text) != 0)
        EF_DIE("cannot read %s", cfg_path);
    char err[256];
    cj_value *cfg = cj_parse((const char *)text.p, text.len, err, sizeof err);
    if (!cfg)
        EF_DIE("%s: %s", argv[1], err);
    trk_add(cfg, TRK_CJ);
    if (cfg->type != CJ_OBJECT)
        EF_DIE("%s: the manifest must be a JSON object", argv[1]);
    const char *elf = cj_str(cj_get(cfg, "elf")), *out = cj_str(cj_get(cfg, "out_pef"));
    const cj_value *imports = cj_get(cfg, "imports");
    if (!elf || !out || !imports || imports->type != CJ_OBJECT)
        EF_DIE("%s: manifest needs \"elf\", \"out_pef\" and an \"imports\" object", argv[1]);
    char *root = ch_dirname(cfg_path);
    trk_add(root, TRK_FREE);
    char *root2 = ch_dirname(root);
    trk_add(root2, TRK_FREE);
    char *elf_p = (!ch_path_is_absolute(elf) && !ch_path_exists(elf)) ? ch_path_join(root2, elf) : ch_xstrdup(elf);
    trk_add(elf_p, TRK_FREE);
    char *out_parent = ch_dirname(out);
    trk_add(out_parent, TRK_FREE);
    char *out_p = (!ch_path_is_absolute(out) && !ch_path_exists(out_parent)) ? ch_path_join(root2, out)
                                                                            : ch_xstrdup(out);
    trk_add(out_p, TRK_FREE);
    const cj_value *sw = cj_get(cfg, "import_stack_words");
    if (sw && sw->type == CJ_OBJECT)
        for (size_t k = 0; k < sw->count; k++)
            if (!cj_get(imports, sw->keys[k]))
                EF_DIE("import_stack_words names symbols not in imports: %s", sw->keys[k]);
    const cj_value *di = cj_get(cfg, "data_imports");
    if (di && di->type == CJ_ARRAY)
        for (size_t k = 0; k < di->count; k++)
            if (di->items[k].type != CJ_STRING || !cj_get(imports, di->items[k].string))
                EF_DIE("data_imports names symbols not in imports: %s",
                       di->items[k].type == CJ_STRING ? di->items[k].string : "?");
    const cj_value *in = cj_get(cfg, "import_names");
    if (in && in->type == CJ_OBJECT)
        for (size_t k = 0; k < in->count; k++)
            if (!cj_get(imports, in->keys[k]) || !cj_str(&in->items[k]))
                EF_DIE("import_names names symbols not in imports: %s", in->keys[k]);
    build_pef(elf_p, cfg, out_p);
    trk_release(mark);
    return 0;
}
