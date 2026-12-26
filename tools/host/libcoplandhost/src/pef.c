/* pef.c — libcoplandhost PEF export hash (ADR-0009). */
#include "coplandhost/pef.h"

/* Arithmetic (sign-extending) right shift by 16 of a 32-bit value, without relying on the
 * implementation-defined behaviour of >> on negative signed integers. */
static uint32_t asr16(uint32_t v) { return (v >> 16) | ((v & 0x80000000u) ? 0xFFFF0000u : 0u); }

uint32_t ch_pef_hash_word(const uint8_t *name, size_t len)
{
    uint32_t h = 0;
    for (size_t k = 0; k < len; k++) {
        h = (h << 1) - asr16(h);
        h ^= name[k];
    }
    return ((uint32_t)len << 16) | ((h ^ asr16(h)) & 0xFFFFu);
}

uint32_t ch_pef_hash_index(uint32_t hash_word, unsigned table_power)
{
    uint32_t mask = table_power >= 32 ? 0xFFFFFFFFu : ((1u << table_power) - 1u);
    uint32_t shifted = table_power >= 32 ? 0u : (hash_word >> table_power);
    return (hash_word ^ shifted) & mask;
}

int ch_pef_enc_hash_slot(uint32_t chain_count, uint32_t first_index, uint32_t *out)
{
    if (chain_count > 0x3FFFu || first_index > 0x3FFFFu)
        return -1;
    *out = (chain_count << 18) | first_index;
    return 0;
}

int ch_pef_enc_symbol(uint32_t sym_class, uint32_t name_offset, uint32_t *out)
{
    if (sym_class > 0xFFu || name_offset > 0xFFFFFFu)
        return -1;
    *out = (sym_class << 24) | name_offset;
    return 0;
}

int ch_pef_enc_set_position(uint32_t offset, uint16_t out[2])
{
    if (offset > 0x3FFFFFFu)
        return -1;
    out[0] = (uint16_t)(0xA000u | (offset >> 16));
    out[1] = (uint16_t)(offset & 0xFFFFu);
    return 0;
}

/* ------------------------------------------------------------------------------- reader */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const uint16_t MACROMAN_HI[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
    0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
    0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
    0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
    0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
    0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
    0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
    0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
    0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7};

char *ch_macroman_to_utf8(const uint8_t *s, size_t len)
{
    ch_buf b;
    ch_buf_init(&b);
    for (size_t i = 0; i < len; i++) {
        unsigned c = s[i] < 0x80 ? s[i] : MACROMAN_HI[s[i] - 0x80];
        if (c < 0x80) {
            ch_buf_u8(&b, (uint8_t)c);
        } else if (c < 0x800) {
            ch_buf_u8(&b, (uint8_t)(0xC0 | (c >> 6)));
            ch_buf_u8(&b, (uint8_t)(0x80 | (c & 0x3F)));
        } else {
            ch_buf_u8(&b, (uint8_t)(0xE0 | (c >> 12)));
            ch_buf_u8(&b, (uint8_t)(0x80 | ((c >> 6) & 0x3F)));
            ch_buf_u8(&b, (uint8_t)(0x80 | (c & 0x3F)));
        }
    }
    ch_buf_u8(&b, 0);
    return (char *)b.p;
}

uint32_t ch_pef_u32(const ch_pef *p, size_t off)
{
    if (off > p->len || p->len - off < 4)
        ch_die("PEF read at %#lx is past the end (%lu bytes)", (unsigned long)off, (unsigned long)p->len);
    return ch_rd32(p->data + off);
}

uint16_t ch_pef_u16(const ch_pef *p, size_t off)
{
    if (off > p->len || p->len - off < 2)
        ch_die("PEF read at %#lx is past the end (%lu bytes)", (unsigned long)off, (unsigned long)p->len);
    return ch_rd16(p->data + off);
}

void ch_pef_open(const uint8_t *data, size_t len, size_t base, ch_pef *p)
{
    memset(p, 0, sizeof *p);
    p->data = data;
    p->len = len;
    p->base = base;
    if (base > len || len - base < 40 || memcmp(data + base, "Joy!peffpwpc", 12) != 0)
        ch_die("No PEF container (Joy!peffpwpc) at offset %#lx", (unsigned long)base);
    p->nsec = ch_pef_u16(p, base + 32);
    p->sec = (ch_pef_section *)ch_xmalloc_array(p->nsec, sizeof *p->sec);
    int loader = -1;
    for (unsigned i = 0; i < p->nsec; i++) {
        size_t h = base + 40 + (size_t)i * 28;
        ch_pef_section *s = &p->sec[i];
        s->name_off = (int32_t)ch_pef_u32(p, h);
        s->default_addr = ch_pef_u32(p, h + 4);
        s->total_len = ch_pef_u32(p, h + 8);
        s->unpacked_len = ch_pef_u32(p, h + 12);
        s->packed_len = ch_pef_u32(p, h + 16);
        s->container_off = ch_pef_u32(p, h + 20);
        uint32_t k = ch_pef_u32(p, h + 24);
        s->kind = (uint8_t)(k >> 24);
        s->share = (uint8_t)(k >> 16);
        s->align = (uint8_t)(k >> 8);
        s->reserved = (uint8_t)k;
        if (loader < 0 && s->kind == 4)
            loader = (int)i;
    }
    if (loader < 0)
        ch_die("PEF has no loader section");
    p->lo = base + p->sec[loader].container_off;
    for (int k = 0; k < 3; k++) {
        p->entry_sec[k] = (int32_t)ch_pef_u32(p, p->lo + 8 * (size_t)k);
        p->entry_off[k] = ch_pef_u32(p, p->lo + 8 * (size_t)k + 4);
    }
    uint32_t *f[] = {&p->n_libs, &p->n_imps, &p->n_rel, &p->rel_off, &p->str_off, &p->hash_off, &p->hash_pow, &p->n_exp};
    for (int k = 0; k < 8; k++)
        *f[k] = ch_pef_u32(p, p->lo + 24 + 4 * (size_t)k);
    /* each library, import and export takes loader bytes (24, 4 and 14), so larger counts cannot be real */
    if ((uint64_t)p->n_libs * 24 > len || (uint64_t)p->n_imps * 4 > len || (uint64_t)p->n_exp * 14 > len ||
        (uint64_t)p->n_rel * 12 > len)
        ch_die("PEF loader counts exceed the file (libs %u, imports %u, exports %u, relocation headers %u)",
               (unsigned)p->n_libs, (unsigned)p->n_imps, (unsigned)p->n_exp, (unsigned)p->n_rel);
    if (p->hash_pow > 30)
        ch_die("PEF export hash table power %u is implausible", (unsigned)p->hash_pow);
}

void ch_pef_close(ch_pef *p)
{
    free(p->sec);
    memset(p, 0, sizeof *p);
}

char *ch_pef_cstr(const ch_pef *p, uint32_t off)
{
    size_t start = p->lo + p->str_off + off;
    if (start >= p->len)
        ch_die("PEF string at %#x is past the end", (unsigned)off);
    const uint8_t *end = (const uint8_t *)memchr(p->data + start, 0, p->len - start);
    if (!end)
        ch_die("PEF string at %#x is not NUL-terminated", (unsigned)off);
    return ch_macroman_to_utf8(p->data + start, (size_t)(end - (p->data + start)));
}

typedef struct {
    const uint8_t *s;
    size_t n, i;
} pidata_cursor;

static uint8_t pid_byte(pidata_cursor *c)
{
    if (c->i >= c->n)
        ch_die("pattern-initialized data ends inside an instruction");
    return c->s[c->i++];
}

static size_t pid_arg(pidata_cursor *c)
{
    size_t v = 0;
    for (;;) {
        uint8_t b = pid_byte(c);
        if (v > (SIZE_MAX >> 7))
            ch_die("pattern-initialized data argument too large");
        v = (v << 7) | (b & 0x7Fu);
        if (!(b & 0x80))
            return v;
    }
}

/* from + count, saturated: a cursor at or past the end only ends the loop, as in Python */
static size_t pid_skip(size_t from, size_t count)
{
    return count > SIZE_MAX - from ? SIZE_MAX : from + count;
}

/* packed[i : i + count] with Python slice clamping */
static void pid_copy(ch_buf *out, pidata_cursor *c, size_t count)
{
    size_t avail = c->i < c->n ? c->n - c->i : 0;
    ch_buf_put(out, c->s + (c->i < c->n ? c->i : c->n), count < avail ? count : avail);
}

void ch_pef_unpack_pidata(const uint8_t *packed, size_t plen, size_t total, ch_buf *out)
{
    pidata_cursor c = {packed, plen, 0};
    ch_buf_init(out);
    while (c.i < c.n) {
        uint8_t b = pid_byte(&c);
        unsigned op = b >> 5;
        size_t count = b & 0x1Fu;
        if (count == 0)
            count = pid_arg(&c);
        if (op == 0) {
            ch_buf_zero(out, count);
        } else if (op == 1) {
            pid_copy(out, &c, count);
            c.i = pid_skip(c.i, count);
        } else if (op == 2) {
            size_t rep = pid_arg(&c) + 1;
            size_t start = c.i;
            for (size_t r = 0; r < rep; r++) {
                c.i = start;
                pid_copy(out, &c, count);
            }
            c.i = pid_skip(start, count);
        } else if (op == 3 || op == 4) {
            size_t custom = pid_arg(&c), rep = pid_arg(&c);
            ch_buf common;
            ch_buf_init(&common);
            if (op == 4) {
                ch_buf_zero(&common, count);
            } else {
                pid_copy(&common, &c, count);
                c.i = pid_skip(c.i, count);
            }
            ch_buf_put(out, common.p, common.len);
            for (size_t r = 0; r < rep; r++) {
                pid_copy(out, &c, custom);
                c.i = pid_skip(c.i, custom);
                ch_buf_put(out, common.p, common.len);
            }
            ch_buf_free(&common);
        } else {
            ch_die("Unknown pidata opcode %u", op);
        }
    }
    if (out->len < total)
        ch_buf_zero(out, total - out->len);
    out->len = total;
}

void ch_pef_section_image(const ch_pef *p, unsigned index, ch_buf *out)
{
    if (index >= p->nsec)
        ch_die("PEF has no section %u", index);
    const ch_pef_section *s = &p->sec[index];
    size_t off = p->base + s->container_off;
    size_t n = off < p->len ? p->len - off : 0;
    if (n > s->packed_len)
        n = s->packed_len;
    if (s->kind == 2) {
        ch_pef_unpack_pidata(p->data + off, n, s->total_len, out);
        return;
    }
    ch_buf_init(out);
    ch_buf_put(out, p->data + (off < p->len ? off : p->len), n);
    if (out->len < s->total_len)
        ch_buf_zero(out, s->total_len - out->len);
}

typedef struct {
    const ch_pef *p;
    const uint16_t *ops;
    size_t nops;
    uint16_t sec;
    uint32_t pos, imp;
    ch_pef_slot *slots;
    size_t nslots;
    int depth;
} reloc_state;

static void set_slot(reloc_state *st, uint32_t imp)
{
    if (imp >= st->p->n_imps)
        ch_die("PEF relocation names import %u of %u", (unsigned)imp, (unsigned)st->p->n_imps);
    for (size_t k = 0; k < st->nslots; k++)
        if (st->slots[k].sec == st->sec && st->slots[k].pos == st->pos) {
            st->slots[k].imp = imp;
            return;
        }
    st->slots = (ch_pef_slot *)ch_xrealloc(st->slots, (st->nslots + 1) * sizeof *st->slots);
    st->slots[st->nslots].sec = st->sec;
    st->slots[st->nslots].pos = st->pos;
    st->slots[st->nslots].imp = imp;
    st->nslots++;
}

static uint16_t op_at(const reloc_state *st, size_t i)
{
    if (i >= st->nops)
        ch_die("PEF relocation program ends inside an instruction");
    return st->ops[i];
}

static size_t reloc_step(reloc_state *st, size_t i);

static void reloc_repeat(reloc_state *st, size_t at, size_t blocks, size_t times)
{
    if (blocks > at)
        ch_die("PEF relocation repeat reaches before the start of the program");
    if (++st->depth > 64)
        ch_die("PEF relocation repeats nested too deeply");
    for (size_t t = 0; t < times; t++)
        for (size_t j = at - blocks; j < at;)
            j = reloc_step(st, j);
    st->depth--;
}

static size_t reloc_step(reloc_state *st, size_t i)
{
    uint16_t op = op_at(st, i++);
    if ((op >> 14) == 0) {                                     /* RelocBySectDWithSkip */
        st->pos += ((op >> 6) & 0xFFu) * 4u + (op & 0x3Fu) * 4u;
    } else if ((op >> 13) == 2) {                              /* run group */
        unsigned sub = (op >> 9) & 0xFu, run = (op & 0x1FFu) + 1u;
        if (sub == 5) {                                        /* RelocImportRun */
            for (unsigned r = 0; r < run; r++) {
                set_slot(st, st->imp);
                st->imp++;
                st->pos += 4;
            }
        } else if (sub == 2) {
            st->pos += 12u * run;                              /* RelocTVector12 */
        } else if (sub == 3 || sub == 4) {
            st->pos += 8u * run;                               /* RelocTVector8 / RelocVTable8 */
        } else {
            st->pos += 4u * run;                               /* RelocBySectC / RelocBySectD */
        }
    } else if ((op >> 13) == 3) {                              /* single group */
        unsigned sub = (op >> 9) & 0xFu, idx = op & 0x1FFu;
        if (sub == 0) {                                        /* RelocSmByImport */
            set_slot(st, idx);
            st->imp = idx + 1;
            st->pos += 4;
        } else if (sub == 3) {                                 /* RelocSmBySection */
            st->pos += 4;
        }
    } else if ((op >> 12) == 8) {                              /* RelocIncrPosition */
        st->pos += (op & 0xFFFu) + 1u;
    } else if ((op >> 12) == 9) {                              /* RelocSmRepeat */
        reloc_repeat(st, i - 1, ((op >> 8) & 0xFu) + 1u, (op & 0xFFu) + 1u);
    } else if ((op >> 10) == 0x28) {                           /* RelocSetPosition */
        st->pos = ((uint32_t)(op & 0x3FFu) << 16) | op_at(st, i);
        i++;
    } else if ((op >> 10) == 0x29) {                           /* RelocLgByImport */
        uint32_t idx = ((uint32_t)(op & 0x3FFu) << 16) | op_at(st, i);
        i++;
        set_slot(st, idx);
        st->imp = idx + 1;
        st->pos += 4;
    } else if ((op >> 10) == 0x2C) {                           /* RelocLgRepeat */
        size_t times = ((size_t)(op & 0x3Fu) << 16) | op_at(st, i);
        reloc_repeat(st, i - 1, ((op >> 6) & 0xFu) + 1u, times);
        i++;
    } else if ((op >> 10) == 0x2D) {                           /* RelocLgSetOrBySection */
        i++;
        if (((op >> 6) & 0xFu) == 0)
            st->pos += 4;
    } else {
        ch_die("Unknown PEF relocation opcode %#06x", (unsigned)op);
    }
    return i;
}

size_t ch_pef_import_slots(const ch_pef *p, ch_pef_slot **out)
{
    reloc_state st;
    memset(&st, 0, sizeof st);
    st.p = p;
    size_t hdr_base = p->lo + 56 + (size_t)p->n_libs * 24 + (size_t)p->n_imps * 4;
    for (uint32_t r = 0; r < p->n_rel; r++) {
        size_t h = hdr_base + (size_t)r * 12;
        st.sec = ch_pef_u16(p, h);
        uint32_t count = ch_pef_u32(p, h + 4), first = ch_pef_u32(p, h + 8);
        if (count > p->len / 2)
            ch_die("PEF relocation count %u exceeds the file", (unsigned)count);
        uint16_t *ops = (uint16_t *)ch_xmalloc_array(count, sizeof *ops);
        for (uint32_t k = 0; k < count; k++)
            ops[k] = ch_pef_u16(p, p->lo + p->rel_off + first + (size_t)k * 2);
        st.ops = ops;
        st.nops = count;
        st.pos = st.imp = 0;
        for (size_t i = 0; i < count;)
            i = reloc_step(&st, i);
        free(ops);
    }
    *out = st.slots;
    return st.nslots;
}

/* Frozen b2s_golden_patcher.py _fragment_toc: the data-section offset of the fragment's TOC is
 * word 1 of any of its own exported transition vectors (class 2, section 1). pef_dump.parse_pef
 * sorts exports by name before _fragment_toc picks tv[0], so the first candidate in NAME order
 * wins: UTF-8 byte order preserves code-point order (the sort key is the mac_roman-decoded
 * name), and equal names keep file order like Python's stable sort. */
typedef struct {
    char *name; /* UTF-8, malloc'd */
    uint32_t val;
} ch_fragment_tvect;

uint32_t ch_pef_fragment_toc(const ch_pef *p)
{
    size_t key_base = p->lo + p->hash_off + ((size_t)1 << p->hash_pow) * 4;
    size_t sym_base = key_base + (size_t)p->n_exp * 4;
    size_t strs = p->lo + p->str_off;
    ch_fragment_tvect *cand;
    ch_buf img;
    size_t i, j, n_cand = 0;
    uint32_t toc;

    if (p->n_exp == 0)
        ch_die("PEF exports no symbols");
    cand = (ch_fragment_tvect *)ch_xmalloc_array(p->n_exp, sizeof *cand);
    for (i = 0; i < p->n_exp; i++) {
        uint32_t key = ch_pef_u32(p, key_base + i * 4);
        uint32_t ca = ch_pef_u32(p, sym_base + i * 10);
        uint32_t val = ch_pef_u32(p, sym_base + i * 10 + 4);
        int16_t sec = (int16_t)ch_pef_u16(p, sym_base + i * 10 + 8);
        uint32_t nlen = key >> 16;
        size_t noff = strs + (ca & 0xFFFFFF);
        if (((ca >> 24) & 0xF) != CH_PEF_TVECT_SYMBOL || sec != 1)
            continue;
        if (noff + nlen > p->len)
            ch_die("PEF export name runs past the end of the container");
        cand[n_cand].val = val;
        cand[n_cand].name = ch_macroman_to_utf8(p->data + noff, nlen);
        n_cand++;
    }
    if (n_cand == 0)
        ch_die("fragment exports no transition vector of its own");
    for (i = 1; i < n_cand; i++) { /* stable insertion sort by name */
        ch_fragment_tvect c = cand[i];
        for (j = i; j > 0 && strcmp(cand[j - 1].name, c.name) > 0; j--)
            cand[j] = cand[j - 1];
        cand[j] = c;
    }
    ch_pef_section_image(p, 1, &img);
    if ((size_t)cand[0].val + 8 > img.len)
        ch_die("transition vector runs past the end of the data section");
    toc = ch_rd32(img.p + cand[0].val + 4);
    ch_buf_free(&img);
    for (i = 0; i < n_cand; i++)
        free(cand[i].name);
    free(cand);
    return toc;
}

/* ---- container writers (mirror b2s_golden_patcher.py pidata_encode / pef_grow_code_section /
 * pef_replace_last_pidata) ---- */

/* One pidata operator header: counts 1..31 fit in the opcode byte, larger counts are a 7-bit
 * base-128 group sequence (most significant group first, continuation bit on all but the last). */
static void pidata_op(ch_buf *out, unsigned code, uint32_t count)
{
    uint8_t groups[8];
    unsigned ng = 0;
    if (count > 0 && count < 32) {
        ch_buf_u8(out, (uint8_t)((code << 5) | count));
        return;
    }
    while (1) {
        groups[ng++] = (uint8_t)(count & 0x7F);
        count >>= 7;
        if (!count)
            break;
    }
    ch_buf_u8(out, (uint8_t)(code << 5));
    for (; ng > 1; ng--)
        ch_buf_u8(out, (uint8_t)(groups[ng - 1] | 0x80));
    ch_buf_u8(out, groups[0]);
}

void ch_pef_pidata_encode(const uint8_t *image, size_t len, ch_buf *out)
{
    size_t i = 0, lit_start = 0;
    int have_lit = 0;
    ch_buf_init(out);
    while (i < len) {
        size_t j = i;
        while (j < len && image[j] == 0)
            j++;
        if (j - i >= 8) {
            if (have_lit) {
                pidata_op(out, 1, (uint32_t)(i - lit_start));
                ch_buf_put(out, image + lit_start, i - lit_start);
                have_lit = 0;
            }
            pidata_op(out, 0, (uint32_t)(j - i));
            i = j;
        } else {
            if (!have_lit) {
                lit_start = i;
                have_lit = 1;
            }
            i++;
        }
    }
    if (have_lit) {
        pidata_op(out, 1, (uint32_t)(len - lit_start));
        ch_buf_put(out, image + lit_start, len - lit_start);
    }
}

void ch_pef_grow_code_section(const uint8_t *pef, size_t len, const uint8_t *extra, size_t extra_len,
                              ch_buf *out, uint32_t *code_len)
{
    unsigned i, nsec = ch_rd16(pef + 32);
    unsigned ci = 0;
    int found = 0;
    const uint8_t *h;
    uint32_t total, unpacked, packed, off;
    size_t end;
    if (extra_len % 4)
        ch_die("extra code must be a multiple of 4 bytes");
    for (i = 0; i < nsec; i++)
        if (pef[40 + 28 * (size_t)i + 24] == 0) { ci = i; found = 1; break; }
    if (!found)
        ch_die("PEF has no code section");
    h = pef + 40 + 28 * (size_t)ci;
    total = ch_rd32(h + 8);
    unpacked = ch_rd32(h + 12);
    packed = ch_rd32(h + 16);
    off = ch_rd32(h + 20);
    if (!(total == unpacked && unpacked == packed))
        ch_die("code section is not a plain unpacked section");
    end = (size_t)off + packed;
    if (end > len)
        ch_die("code section runs past the end of the PEF");
    ch_buf_init(out);
    ch_buf_reserve(out, len + extra_len);
    ch_buf_put(out, pef, end);
    ch_buf_put(out, extra, extra_len);
    ch_buf_put(out, pef + end, len - end);
    for (i = 0; i < nsec; i++) {
        uint8_t *hi = out->p + 40 + 28 * (size_t)i;
        if (i == ci) {
            ch_wr32(hi + 8, total + (uint32_t)extra_len);
            ch_wr32(hi + 12, unpacked + (uint32_t)extra_len);
            ch_wr32(hi + 16, packed + (uint32_t)extra_len);
        } else {
            uint32_t o = ch_rd32(hi + 20);
            if ((size_t)o >= end)
                ch_wr32(hi + 20, o + (uint32_t)extra_len);
        }
    }
    *code_len = total;
}

void ch_pef_replace_last_pidata(const uint8_t *pef, size_t len, const uint8_t *image, size_t image_len,
                                ch_buf *out)
{
    unsigned i, nsec = ch_rd16(pef + 32);
    unsigned di = 0;
    int found = 0;
    size_t h;
    uint32_t unpacked, off;
    ch_buf enc;
    for (i = 0; i < nsec; i++)
        if (pef[40 + 28 * (size_t)i + 24] == 2) { di = i; found = 1; break; }
    if (!found)
        ch_die("PEF has no pattern-initialized data section");
    h = 40 + 28 * (size_t)di;
    unpacked = ch_rd32(pef + h + 12);
    off = ch_rd32(pef + h + 20);
    if (off > len)
        ch_die("data section runs past the end of the PEF");
    if (image_len != unpacked)
        ch_die("new data image must keep the initialized size");
    for (i = 0; i < nsec; i++)
        if ((size_t)ch_rd32(pef + 40 + 28 * (size_t)i + 20) > off)
            ch_die("data section is not the last section in the file");
    ch_pef_pidata_encode(image, image_len, &enc);
    ch_buf_init(out);
    ch_buf_reserve(out, off + enc.len);
    ch_buf_put(out, pef, off);
    ch_buf_put(out, enc.p, enc.len);
    ch_wr32(out->p + h + 16, (uint32_t)enc.len);
    ch_buf_free(&enc);
}

/* Mirror b2s_golden_patcher.py pef_add_weak_import_library: append a weak import-library entry
 * (no symbols) to the loader section, shifting reloc/string/hash offsets by the entry and the
 * export-hash offset by the entry plus the padded name. */
void ch_pef_add_weak_import_library(const uint8_t *pef, size_t len, const char *lib_name, ch_buf *out)
{
    unsigned i, nsec, loader_idx = 0;
    int found = 0;
    size_t lh_off, coff, packed, libs_end, name_len, padded, new_len;
    uint32_t nlibs, nsyms, nrelsec, reloc_off, str_off, hash_off, hash_pow, nexp;
    uint32_t main_s, main_o, init_s, init_o, term_s, term_o; /* sign preserved in the bytes */
    const uint8_t *ld;
    uint8_t entry[24];

    if (len < 12 || memcmp(pef, "Joy!peff", 8) != 0 || memcmp(pef + 8, "pwpc", 4) != 0)
        ch_die("not a PowerPC PEF container");
    for (const char *q = lib_name; *q; q++)
        if ((unsigned char)*q > 0x7F)
            ch_die("library name must be ASCII for the mac_roman import-library entry");
    nsec = ch_rd16(pef + 32);
    for (i = 0; i < nsec; i++)
        if (pef[40 + 28 * (size_t)i + 24] == 4) { loader_idx = i; found = 1; } /* last one wins */
    if (!found)
        ch_die("PEF has no loader section");
    lh_off = 40 + 28 * (size_t)loader_idx;
    if (lh_off + 24 > len)
        ch_die("loader section header runs past the end of the PEF");
    coff = ch_rd32(pef + lh_off + 20);
    packed = ch_rd32(pef + lh_off + 16);
    if (coff + packed != len)
        ch_die("loader section is not the last section in the container");
    ld = pef + coff;
    if (packed < 56)
        ch_die("loader section is too small for a loader header");
    main_s = ch_rd32(ld + 0);  main_o = ch_rd32(ld + 4);
    init_s = ch_rd32(ld + 8);  init_o = ch_rd32(ld + 12);
    term_s = ch_rd32(ld + 16); term_o = ch_rd32(ld + 20);
    nlibs = ch_rd32(ld + 24);  nsyms = ch_rd32(ld + 28);
    nrelsec = ch_rd32(ld + 32); reloc_off = ch_rd32(ld + 36);
    str_off = ch_rd32(ld + 40); hash_off = ch_rd32(ld + 44);
    hash_pow = ch_rd32(ld + 48); nexp = ch_rd32(ld + 52);

    /* refuse a duplicate import library (mac_roman is bijective on 0x00..0x7F, so a raw compare
     * against the ASCII lib_name is equivalent to the frozen decode-then-compare) */
    for (uint32_t k = 0; k < nlibs; k++) {
        uint32_t name_off = ch_rd32(ld + 56 + 24 * (size_t)k);
        size_t start = (size_t)str_off + name_off, end = start;
        if (start >= packed)
            ch_die("import-library name offset runs past the end of the loader section");
        while (end < packed && ld[end] != 0)
            end++;
        if (end >= packed)
            ch_die("import-library name is not NUL-terminated");
        if (end - start == strlen(lib_name) && memcmp(ld + start, lib_name, end - start) == 0)
            ch_die("%s is already an import library", lib_name);
    }

    name_len = strlen(lib_name) + 1;                     /* name + NUL */
    padded = name_len + ((4 - (name_len % 4)) % 4);     /* pad to a multiple of 4 */
    libs_end = 56 + 24 * (size_t)nlibs;
    new_len = packed + 24 + padded;

    ch_buf_init(out);
    ch_buf_reserve(out, coff + new_len);
    ch_buf_put(out, pef, coff);                         /* everything before the loader data */
    /* new loader header */
    ch_buf_u32(out, main_s);   ch_buf_u32(out, main_o);
    ch_buf_u32(out, init_s);   ch_buf_u32(out, init_o);
    ch_buf_u32(out, term_s);   ch_buf_u32(out, term_o);
    ch_buf_u32(out, nlibs + 1);
    ch_buf_u32(out, nsyms);
    ch_buf_u32(out, nrelsec);
    ch_buf_u32(out, reloc_off + 24);
    ch_buf_u32(out, str_off + 24);
    ch_buf_u32(out, hash_off + 24 + (uint32_t)padded);
    ch_buf_u32(out, hash_pow);
    ch_buf_u32(out, nexp);
    /* existing import-library entries, then the new weak entry */
    ch_buf_put(out, ld + 56, libs_end - 56);
    ch_wr32(entry + 0, hash_off - str_off);            /* new_name_off = hash_off - str_off */
    ch_wr32(entry + 4, 0);
    ch_wr32(entry + 8, 0);
    ch_wr32(entry + 12, 0);
    ch_wr32(entry + 16, nsyms);
    entry[20] = 0x40;                                  /* kPEFWeakImportLibMask */
    entry[21] = 0;
    ch_wr16(entry + 22, 0);
    ch_buf_put(out, entry, 24);
    /* relocations + string table, then the new name, then the hash table + exports */
    ch_buf_put(out, ld + libs_end, hash_off - libs_end);
    ch_buf_put(out, lib_name, strlen(lib_name));
    ch_buf_u8(out, 0);
    ch_buf_zero(out, padded - name_len);
    ch_buf_put(out, ld + hash_off, packed - hash_off);
    /* the loader section header now describes the grown section */
    ch_wr32(out->p + lh_off + 8, (uint32_t)new_len);
    ch_wr32(out->p + lh_off + 12, (uint32_t)new_len);
    ch_wr32(out->p + lh_off + 16, (uint32_t)new_len);
}

void ch_pef_append_import(const uint8_t *pef, size_t len, const char *lib_name, const char *sym_name,
                          uint32_t sym_class, int weak, ch_buf *out, uint32_t *slot, uint32_t *di)
{
    unsigned i, nsec, loader_idx = 0, data_idx = 0;
    int found_l = 0, found_d = 0, k_data = -1;
    size_t lh_off, dh_off, coff, packed, sym_tab, rh_tab, strs_len, pad, x;
    size_t lib_noff;
    uint32_t sym_noff; /* 24-bit name offset in the import symbol entry */
    uint32_t nlibs, nsyms, nrel, rel_off, str_off, hash_off, hash_pow, nexp;
    uint32_t h0, h1, h2, h3, h4, h5, h8, h12, h13;
    uint32_t data_total, new_slot, new_str_off, new_hash_off, out_len;
    uint32_t lib_options, sym_flags, sym_word;
    const uint8_t *ld;
    uint8_t lib_entry[24], sym_w[4];
    ch_buf ns, rhs_buf;
    int large;          /* the new import's index does not fit RelocSmByImport */
    uint32_t rel_words; /* halfwords of the appended relocation program */

    if (len < 12 || memcmp(pef, "Joy!peff", 8) != 0 || memcmp(pef + 8, "pwpc", 4) != 0)
        ch_die("not a PowerPC PEF container");
    for (const char *q = lib_name; *q; q++)
        if ((unsigned char)*q > 0x7F)
            ch_die("library name must be ASCII for the mac_roman import-library entry");
    for (const char *q = sym_name; *q; q++)
        if ((unsigned char)*q > 0x7F)
            ch_die("symbol name must be ASCII for the mac_roman imported-symbol entry");
    nsec = ch_rd16(pef + 32);
    for (i = 0; i < nsec; i++) {
        size_t h_off = 40 + 28 * (size_t)i;
        if (h_off + 28 > len)
            ch_die("section header runs past the end of the PEF");
        if (!found_l && pef[h_off + 24] == 4) { loader_idx = i; found_l = 1; } /* first wins */
        if (!found_d && (pef[h_off + 24] == 1 || pef[h_off + 24] == 2)) { data_idx = i; found_d = 1; }
    }
    if (!found_l)
        ch_die("PEF has no loader section");
    if (!found_d)
        ch_die("PEF has no data section");
    lh_off = 40 + 28 * (size_t)loader_idx;
    dh_off = 40 + 28 * (size_t)data_idx;
    coff = ch_rd32(pef + lh_off + 20);
    packed = ch_rd32(pef + lh_off + 16);
    if (coff + packed != len)
        ch_die("loader section is not the last section in the container");
    ld = pef + coff;
    if (packed < 56)
        ch_die("loader section is too small for a loader header");
    h0 = ch_rd32(ld + 0);  h1 = ch_rd32(ld + 4);
    h2 = ch_rd32(ld + 8);  h3 = ch_rd32(ld + 12);
    h4 = ch_rd32(ld + 16); h5 = ch_rd32(ld + 20);
    nlibs = ch_rd32(ld + 24);  nsyms = ch_rd32(ld + 28);
    nrel = ch_rd32(ld + 32);  rel_off = ch_rd32(ld + 36);
    str_off = ch_rd32(ld + 40); hash_off = ch_rd32(ld + 44);
    hash_pow = ch_rd32(ld + 48); nexp = ch_rd32(ld + 52);
    h8 = nrel; h12 = hash_pow; h13 = nexp;

    sym_tab = 56 + 24 * (size_t)nlibs;
    rh_tab = sym_tab + 4 * (size_t)nsyms;
    if (rh_tab + 12 * (size_t)nrel > packed)
        ch_die("relocation handle table runs past the end of the loader section");

    /* the data section's relocation block must be the last block (end at the string table) */
    for (size_t k = 0; k < nrel; k++)
        if (ch_rd16(ld + rh_tab + 12 * k) == (uint16_t)data_idx) { k_data = (int)k; break; }
    if (k_data < 0)
        ch_die("data section has no relocation block");
    {
        uint32_t first = ch_rd32(ld + rh_tab + 12 * (size_t)k_data + 8);
        uint32_t cnt = ch_rd32(ld + rh_tab + 12 * (size_t)k_data + 4);
        if (rel_off + first + 2 * cnt != str_off)
            ch_die("data relocation block is not the last block");
    }

    data_total = ch_rd32(pef + dh_off + 8);
    new_slot = (data_total + 3) & ~3u;                  /* one more zero-filled word for the TOC slot */
    /* RelocSmByImport has a 9-bit index; a larger one would turn into another instruction */
    large = nsyms > 0x1FFu;
    if (nsyms > 0x3FFFFFFu)
        ch_die("too many imported symbols for RelocLgByImport (%u)", (unsigned)nsyms);
    rel_words = large ? 4u : 3u;
    new_str_off = str_off + 28 + 2 * rel_words; /* library(24) + symbol(4) + relocs shift the tables */
    strs_len = hash_off - str_off;                     /* len(ld[str_off:hash_off]) */
    lib_noff = strs_len;

    /* new string table = existing strings + lib_name NUL + sym_name NUL + pad to a multiple of 4 */
    ch_buf_init(&ns);
    ch_buf_reserve(&ns, strs_len + strlen(lib_name) + 1 + strlen(sym_name) + 1 + 4);
    ch_buf_put(&ns, ld + str_off, strs_len);
    ch_buf_put(&ns, lib_name, strlen(lib_name));
    ch_buf_u8(&ns, 0);
    if (ns.len > 0xFFFFFFu) /* PEF import symbols hold a 24-bit name offset */
        ch_die("import name table too large for a 24-bit name offset (%zu bytes)", ns.len);
    sym_noff = (uint32_t)ns.len;
    ch_buf_put(&ns, sym_name, strlen(sym_name));
    ch_buf_u8(&ns, 0);
    x = (size_t)new_str_off + ns.len;
    pad = (4 - (x % 4)) % 4;
    ch_buf_zero(&ns, pad);
    new_hash_off = new_str_off + (uint32_t)ns.len;

    lib_options = weak ? 0x40u : 0u;                   /* kPEFWeakImportLibMask */
    sym_flags = weak ? 0x80u : 0u;                    /* kPEFWeakImportSymMask */
    sym_word = ((sym_class | sym_flags) << 24) | sym_noff;

    /* relocation handle table, data block's count grown by the
     * new RelocSetPosition (2 halfwords) + RelocSmByImport (1) or RelocLgByImport (2) */
    ch_buf_init(&rhs_buf);
    ch_buf_reserve(&rhs_buf, 12 * (size_t)nrel);
    ch_buf_put(&rhs_buf, ld + rh_tab, 12 * (size_t)nrel);
    ch_wr32(rhs_buf.p + 12 * (size_t)k_data + 4, ch_rd32(rhs_buf.p + 12 * (size_t)k_data + 4) + rel_words);

    /* assemble the whole container: everything before the loader data, then the new loader section */
    ch_buf_init(out);
    ch_buf_reserve(out, coff + packed + ns.len + 128);
    ch_buf_put(out, pef, coff);
    ch_buf_u32(out, h0);  ch_buf_u32(out, h1);         /* main entry (sign preserved in the bytes) */
    ch_buf_u32(out, h2);  ch_buf_u32(out, h3);         /* init entry */
    ch_buf_u32(out, h4);  ch_buf_u32(out, h5);         /* term entry */
    ch_buf_u32(out, nlibs + 1);
    ch_buf_u32(out, nsyms + 1);
    ch_buf_u32(out, h8);                               /* nrel */
    ch_buf_u32(out, rel_off + 28);
    ch_buf_u32(out, new_str_off);
    ch_buf_u32(out, new_hash_off);
    ch_buf_u32(out, h12);                              /* hash table power */
    ch_buf_u32(out, h13);                              /* export count */
    ch_buf_put(out, ld + 56, sym_tab - 56);            /* existing import-library entries */
    ch_wr32(lib_entry + 0, (uint32_t)lib_noff);
    ch_wr32(lib_entry + 4, 0);
    ch_wr32(lib_entry + 8, 0);
    ch_wr32(lib_entry + 12, 1);                        /* cnt = 1 */
    ch_wr32(lib_entry + 16, nsyms);                    /* first = old symbol count */
    lib_entry[20] = (uint8_t)lib_options;
    lib_entry[21] = 0;
    ch_wr16(lib_entry + 22, 0);
    ch_buf_put(out, lib_entry, 24);
    ch_buf_put(out, ld + sym_tab, rh_tab - sym_tab);   /* existing imported-symbol words */
    ch_wr32(sym_w + 0, sym_word);
    ch_buf_put(out, sym_w, 4);
    ch_buf_put(out, rhs_buf.p, rhs_buf.len);           /* relocation handles */
    ch_buf_put(out, ld + rel_off, str_off - rel_off); /* existing relocation opcodes */
    ch_buf_u16(out, (uint16_t)(0xA000u | ((new_slot >> 16) & 0x3FFu))); /* RelocSetPosition, high */
    ch_buf_u16(out, (uint16_t)(new_slot & 0xFFFFu));                         /* RelocSetPosition, low */
    if (large) {
        ch_buf_u16(out, (uint16_t)(0xA400u | ((nsyms >> 16) & 0x3FFu)));    /* RelocLgByImport, high */
        ch_buf_u16(out, (uint16_t)(nsyms & 0xFFFFu));                       /* RelocLgByImport, low */
    } else {
        ch_buf_u16(out, (uint16_t)(0x6000u | nsyms));                       /* RelocSmByImport(index) */
    }
    ch_buf_put(out, ns.p, ns.len);                   /* new string table */
    ch_buf_put(out, ld + hash_off, packed - hash_off); /* export hash table + exports */
    ch_buf_free(&ns);
    ch_buf_free(&rhs_buf);

    /* data section totalSize grows by one zero word; loader section total/unpacked/packed = new size */
    ch_wr32(out->p + dh_off + 8, new_slot + 4);
    out_len = (uint32_t)(out->len - coff);
    ch_wr32(out->p + lh_off + 8, out_len);
    ch_wr32(out->p + lh_off + 12, out_len);
    ch_wr32(out->p + lh_off + 16, out_len);

    if (slot) *slot = new_slot;
    if (di) *di = data_idx;
}

void ch_pef_loader_last(const uint8_t *pef, size_t len, ch_buf *out)
{
    unsigned i, nsec, loader_idx = 0, a, b;
    int found = 0;
    size_t max_off = 0;
    unsigned order_n = 0;
    unsigned *order;

    if (len < 12 || memcmp(pef, "Joy!peff", 8) != 0 || memcmp(pef + 8, "pwpc", 4) != 0)
        ch_die("not a PowerPC PEF container");
    nsec = ch_rd16(pef + 32);
    if (40 + 28 * (size_t)nsec > len)
        ch_die("section headers run past the end of the PEF");
    for (i = 0; i < nsec; i++) {
        size_t h_off = 40 + 28 * (size_t)i;
        if (pef[h_off + 24] == 4 && !found) {
            loader_idx = i;
            found = 1; /* first wins, like the frozen [..][0] */
        }
        if (ch_rd32(pef + h_off + 16) && (size_t)ch_rd32(pef + h_off + 20) > max_off)
            max_off = ch_rd32(pef + h_off + 20); /* packed @16, container offset @20 */
    }
    if (!found)
        ch_die("PEF has no loader section");
    if ((size_t)ch_rd32(pef + 40 + 28 * (size_t)loader_idx + 20) == max_off) {
        ch_buf_init(out); /* the loader is already last: pass the container through unchanged */
        ch_buf_reserve(out, len);
        ch_buf_put(out, pef, len);
        return;
    }
    order = (unsigned *)ch_xmalloc_array(nsec, sizeof *order);
    for (i = 0; i < nsec; i++)
        if (i != loader_idx && ch_rd32(pef + 40 + 28 * (size_t)i + 16))
            order[order_n++] = i;
    for (a = 1; a < order_n; a++) { /* stable insertion sort by old file offset */
        unsigned key = order[a];
        uint32_t koff = ch_rd32(pef + 40 + 28 * (size_t)key + 20);
        for (b = a; b > 0 && ch_rd32(pef + 40 + 28 * (size_t)order[b - 1] + 20) > koff; b--)
            order[b] = order[b - 1];
        order[b] = key;
    }
    order[order_n++] = loader_idx;

    ch_buf_init(out);
    ch_buf_reserve(out, len + 16 * nsec + 64);
    ch_buf_put(out, pef, 40 + 28 * (size_t)nsec);
    for (a = 0; a < order_n; a++) {
        size_t h_off = 40 + 28 * (size_t)order[a];
        size_t off = ch_rd32(pef + h_off + 20);
        uint32_t packed = ch_rd32(pef + h_off + 16);
        if (off + packed > len)
            ch_die("section runs past the end of the PEF");
        ch_buf_zero(out, (16 - (out->len % 16)) % 16);
        ch_wr32(out->p + h_off + 20, (uint32_t)out->len);
        ch_buf_put(out, pef + off, packed);
    }
    free(order);
}

/* ---------------------------------------------------------------- loader-only re-export rebuild */

static void lo_check_ascii(const char *s, const char *what)
{
    for (; *s; s++)
        if ((unsigned char)*s > 0x7F)
            ch_die("%s must be ASCII for the mac_roman loader string", what);
}

/* One pass over a loader-only container. lib == NULL: re-lay the tables unchanged. Otherwise add the
 * import library entry + imported symbol + exported re-export described at ch_pef_add_reexport. */
static void lo_build(const uint8_t *pef, size_t len, const char *lib, const char *sym, uint32_t cls,
                     ch_buf *out)
{
    const uint8_t *sh, *ld;
    size_t coff, packed, libs_end, imps_end, keys_off, syms_off, i, add = lib ? 1 : 0;
    uint32_t nl, ni, nrel, rel_off, str_off, hash_off, pow, nexp, nslots, s;
    size_t strs_len, new_strs_len, name_pad;
    uint32_t lib_off = 0, lib_v0 = 0, lib_v1 = 0, sym_off = 0, new_key = 0, w;
    int lib_found = 0;
    uint32_t *slot_of, *cnt, *start, *order;
    size_t n_all;
    ch_buf strs;

    if (len < 40 + 28 + 56 || memcmp(pef, "Joy!peffpwpc", 12) != 0)
        ch_die("not a PowerPC PEF container");
    if (ch_rd16(pef + 32) != 1)
        ch_die("loader-only PEF expected (exactly one section)");
    sh = pef + 40;
    if (sh[24] != 4)
        ch_die("the only section is not the loader section");
    coff = ch_rd32(sh + 20);
    packed = ch_rd32(sh + 16);
    if (coff > len || packed > len - coff || packed < 56)
        ch_die("loader section runs past the end of the PEF");
    for (i = coff + packed; i < len; i++)
        if (pef[i] != 0)
            ch_die("non-zero bytes after the loader section of a loader-only PEF");
    ld = pef + coff;
    nl = ch_rd32(ld + 24);
    ni = ch_rd32(ld + 28);
    nrel = ch_rd32(ld + 32);
    rel_off = ch_rd32(ld + 36);
    str_off = ch_rd32(ld + 40);
    hash_off = ch_rd32(ld + 44);
    pow = ch_rd32(ld + 48);
    nexp = ch_rd32(ld + 52);
    if (nrel != 0)
        ch_die("loader-only PEF with relocations is not supported");
    if (pow > 16)
        ch_die("export hash table power %u is implausible", (unsigned)pow);
    nslots = 1u << pow;
    if ((uint64_t)nl * 24 + (uint64_t)ni * 4 + 56 > packed)
        ch_die("loader library/import tables run past the end of the loader section");
    libs_end = 56 + 24 * (size_t)nl;
    imps_end = libs_end + 4 * (size_t)ni;
    if (rel_off != imps_end || str_off != imps_end || hash_off < str_off || hash_off > packed)
        ch_die("loader-only PEF expected: string table must follow the imported symbols directly");
    keys_off = (size_t)hash_off + 4 * (size_t)nslots;
    syms_off = keys_off + 4 * (size_t)nexp;
    if ((uint64_t)nexp * 14 + (uint64_t)nslots * 4 + hash_off != (uint64_t)packed ||
        syms_off + 10 * (size_t)nexp != packed)
        ch_die("loader must end exactly after the export tables");
    strs_len = hash_off - str_off;

    ch_buf_init(&strs);
    ch_buf_put(&strs, ld + str_off, strs_len);
    if (add) {
        size_t slen = strlen(sym) + 1;
        for (i = 0; i < nl; i++) {
            uint32_t no = ch_rd32(ld + 56 + 24 * i);
            if (no < strs_len && strlen(lib) + 1 <= strs_len - no &&
                memcmp(ld + str_off + no, lib, strlen(lib) + 1) == 0) {
                lib_found = 1;
                lib_off = no;
                lib_v0 = ch_rd32(ld + 56 + 24 * i + 4);
                lib_v1 = ch_rd32(ld + 56 + 24 * i + 8);
                break;
            }
        }
        if (!lib_found) {
            lib_off = (uint32_t)strs.len;
            ch_buf_put(&strs, lib, strlen(lib) + 1);
        }
        sym_off = (uint32_t)strs.len;
        ch_buf_put(&strs, sym, slen);
        name_pad = (4 - (strs.len & 3)) & 3;
        ch_buf_zero(&strs, name_pad);
        new_key = ch_pef_hash_word((const uint8_t *)sym, strlen(sym));
        /* the name must not be exported already */
        for (i = 0; i < nexp; i++) {
            if (ch_rd32(ld + keys_off + 4 * i) == new_key) {
                uint32_t no = ch_rd32(ld + syms_off + 10 * i) & 0xFFFFFFu;
                if (no < strs_len && strlen(sym) + 1 <= strs_len - no &&
                    memcmp(ld + str_off + no, sym, strlen(sym) + 1) == 0)
                    ch_die("%s is already exported", sym);
            }
        }
    }
    new_strs_len = strs.len;
    if (new_strs_len > 0xFFFFFFu)
        ch_die("loader string table too large for 24-bit name offsets");

    /* group the exports (old, then the new one) by hash slot, stable inside a slot */
    n_all = (size_t)nexp + add;
    slot_of = (uint32_t *)ch_xmalloc_array(n_all ? n_all : 1, sizeof *slot_of);
    order = (uint32_t *)ch_xmalloc_array(n_all ? n_all : 1, sizeof *order);
    cnt = (uint32_t *)ch_xmalloc_array(nslots, sizeof *cnt);
    start = (uint32_t *)ch_xmalloc_array(nslots, sizeof *start);
    memset(cnt, 0, (size_t)nslots * sizeof *cnt);
    for (i = 0; i < n_all; i++) {
        uint32_t key = i < nexp ? ch_rd32(ld + keys_off + 4 * i) : new_key;
        slot_of[i] = ch_pef_hash_index(key, pow);
        cnt[slot_of[i]]++;
    }
    for (s = 0, w = 0; s < nslots; s++) {
        start[s] = w;
        w += cnt[s];
    }
    for (i = 0; i < n_all; i++)
        order[start[slot_of[i]]++] = (uint32_t)i;
    for (s = 0, w = 0; s < nslots; s++) {
        start[s] = w;
        w += cnt[s];
    }

    ch_buf_init(out);
    ch_buf_put(out, pef, coff);
    ch_buf_put(out, ld, 24); /* main, init, term entry words */
    ch_buf_u32(out, nl + (uint32_t)add);
    ch_buf_u32(out, ni + (uint32_t)add);
    ch_buf_u32(out, 0);
    {
        uint32_t new_str_off = (uint32_t)(56 + 24 * (size_t)(nl + add) + 4 * (size_t)(ni + add));
        ch_buf_u32(out, new_str_off);
        ch_buf_u32(out, new_str_off);
        ch_buf_u32(out, new_str_off + (uint32_t)new_strs_len);
    }
    ch_buf_u32(out, pow);
    ch_buf_u32(out, nexp + (uint32_t)add);
    ch_buf_put(out, ld + 56, libs_end - 56);
    if (add) {
        ch_buf_u32(out, lib_off);
        ch_buf_u32(out, lib_v0);
        ch_buf_u32(out, lib_v1);
        ch_buf_u32(out, 1);   /* one imported symbol */
        ch_buf_u32(out, ni);  /* first = the old import count */
        ch_buf_u32(out, 0);   /* options 0, reserved */
    }
    ch_buf_put(out, ld + libs_end, imps_end - libs_end);
    if (add) {
        if (ch_pef_enc_symbol(cls, sym_off, &w) != 0)
            ch_die("import symbol class or name offset does not fit its field");
        ch_buf_u32(out, w);
    }
    ch_buf_put(out, strs.p, strs.len);
    for (s = 0; s < nslots; s++) {
        if (ch_pef_enc_hash_slot(cnt[s], start[s], &w) != 0)
            ch_die("export hash slot %u: chain count or first index does not fit", (unsigned)s);
        ch_buf_u32(out, w);
    }
    for (i = 0; i < n_all; i++) {
        uint32_t o = order[i];
        ch_buf_u32(out, o < nexp ? ch_rd32(ld + keys_off + 4 * (size_t)o) : new_key);
    }
    for (i = 0; i < n_all; i++) {
        uint32_t o = order[i];
        if (o < nexp)
            ch_buf_put(out, ld + syms_off + 10 * (size_t)o, 10);
        else {
            if (ch_pef_enc_symbol(cls, sym_off, &w) != 0)
                ch_die("export symbol class or name offset does not fit its field");
            ch_buf_u32(out, w);
            ch_buf_u32(out, ni);   /* value = the new import's index */
            ch_buf_u16(out, 0xFFFDu); /* section -3: re-export of an import */
        }
    }
    ch_buf_zero(out, (16 - (out->len & 15)) & 15);
    {
        uint32_t ll = (uint32_t)(56 + 24 * (size_t)(nl + add) + 4 * (size_t)(ni + add) + new_strs_len +
                                 4 * (size_t)nslots + 14 * (size_t)(nexp + add));
        /* packed length always; total/unpacked length follow it only when they equalled it (D11E4's
         * InterfaceLib/DragLib loaders carry 0 there, and the unchanged rebuild must reproduce that) */
        if (ch_rd32(pef + 40 + 8) == (uint32_t)packed)
            ch_wr32(out->p + 40 + 8, ll);
        if (ch_rd32(pef + 40 + 12) == (uint32_t)packed)
            ch_wr32(out->p + 40 + 12, ll);
        ch_wr32(out->p + 40 + 16, ll);
    }
    free(slot_of);
    free(order);
    free(cnt);
    free(start);
    ch_buf_free(&strs);
}

void ch_pef_loader_only_rebuild(const uint8_t *pef, size_t len, ch_buf *out)
{
    lo_build(pef, len, NULL, NULL, 0, out);
}

void ch_pef_add_reexport(const uint8_t *pef, size_t len, const char *lib_name, const char *sym_name,
                         uint32_t sym_class, ch_buf *out)
{
    ch_buf ctl;

    lo_check_ascii(lib_name, "library name");
    lo_check_ascii(sym_name, "symbol name");
    lo_build(pef, len, NULL, NULL, 0, &ctl);
    if (ctl.len != len || memcmp(ctl.p, pef, len) != 0)
        ch_die("loader-only PEF: the export tables are not in the slot-grouped order the rebuild "
               "reproduces; refusing to change them");
    ch_buf_free(&ctl);
    lo_build(pef, len, lib_name, sym_name, sym_class, out);
}

/* ---------------------------------------------------------------- new exports in a fragment with code */

typedef struct {
    size_t hdr;          /* section header offset in the container */
    uint32_t off, packed;
    const uint8_t *body; /* new contents */
    size_t body_len;
} xp_sec;

/* The file's sections with contents, laid out again: file order kept, each at a 16-byte offset. The
 * alignment gaps are not always zero in D11E4's containers, so their bytes are carried over (a longer
 * gap ends in zeros). */
static void xp_layout(const uint8_t *pef, unsigned nsec, xp_sec *sec, ch_buf *out)
{
    unsigned *order = (unsigned *)ch_xmalloc_array(nsec, sizeof *order);
    unsigned i, j, n = 0;
    size_t old_end = 40 + 28 * (size_t)nsec;

    for (i = 0; i < nsec; i++)
        if (sec[i].packed) {
            for (j = n++; j > 0 && sec[order[j - 1]].off > sec[i].off; j--)
                order[j] = order[j - 1];
            order[j] = i;
        }
    ch_buf_init(out);
    ch_buf_put(out, pef, old_end);
    for (j = 0; j < n; j++) {
        xp_sec *s = &sec[order[j]];
        size_t pad = (16u - (out->len & 15u)) & 15u, gap, keep;

        if (s->off < old_end)
            ch_die("PEF sections overlap");
        gap = s->off - old_end;
        keep = gap < pad ? gap : pad;
        ch_buf_put(out, pef + old_end, keep);
        ch_buf_zero(out, pad - keep);
        ch_wr32(out->p + s->hdr + 20, (uint32_t)out->len);
        ch_wr32(out->p + s->hdr + 16, (uint32_t)s->body_len);
        ch_buf_put(out, s->body, s->body_len);
        old_end = (size_t)s->off + s->packed;
    }
    free(order);
}

typedef struct {
    const char *name;
    uint32_t cls, value;
    uint16_t section;
} xp_new;

static const uint8_t *xp_name_at(const uint8_t *strs, size_t strs_len, uint32_t off, size_t len)
{
    if (off > strs_len || len > strs_len - off)
        ch_die("PEF name lies outside the loader string table");
    return strs + off;
}

static void xp_build(const uint8_t *pef, size_t len, const char *lib, const ch_pef_alias *aliases,
                     size_t n_alias, const uint8_t *code, size_t code_len, const char *const *names,
                     size_t n_names, ch_buf *out)
{
    unsigned nsec, i, code_i = 0, data_i = 0, ld_i = 0, n_code = 0, n_data = 0, n_ld = 0;
    xp_sec *sec;
    const uint8_t *ld, *strs;
    uint32_t nl, ni, nrel, rel_off, str_off, hash_off, pow, nexp, nslots, s, w, tvect_off = 0;
    size_t packed, libs_end, imps_end, keys_off, syms_off, strs_len, k, n_new, n_all;
    size_t data_block_end = 0, data_hdr = 0, rel_len, ins_at;
    uint32_t data_total = 0, data_unp = 0;
    xp_new *nw;
    uint32_t *new_key, *new_name_off, *slot_of, *cnt, *start, *order;
    ch_buf new_strs, loader, code_body, data_body;
    int adding = n_alias || n_names;

    if (len < 40 || memcmp(pef, "Joy!peffpwpc", 12) != 0)
        ch_die("not a PowerPC PEF container");
    nsec = ch_rd16(pef + 32);
    if (nsec == 0 || 40 + 28 * (size_t)nsec > len)
        ch_die("section headers run past the end of the PEF");
    sec = (xp_sec *)ch_xmalloc_array(nsec, sizeof *sec);
    for (i = 0; i < nsec; i++) {
        xp_sec *x = &sec[i];
        x->hdr = 40 + 28 * (size_t)i;
        x->packed = ch_rd32(pef + x->hdr + 16);
        x->off = ch_rd32(pef + x->hdr + 20);
        if (x->off > len || x->packed > len - x->off)
            ch_die("section runs past the end of the PEF");
        x->body = pef + x->off;
        x->body_len = x->packed;
        switch (pef[x->hdr + 24]) {
        case 0: code_i = i; n_code++; break;
        case 2: data_i = i; n_data++; break;
        case 4: ld_i = i; n_ld++; break;
        default: break;
        }
    }
    if (n_code != 1 || n_data != 1 || n_ld != 1)
        ch_die("PEF needs one code, one pattern data and one loader section");

    ld = sec[ld_i].body;
    packed = sec[ld_i].packed;
    if (packed < 56)
        ch_die("loader section is too short");
    nl = ch_rd32(ld + 24);
    ni = ch_rd32(ld + 28);
    nrel = ch_rd32(ld + 32);
    rel_off = ch_rd32(ld + 36);
    str_off = ch_rd32(ld + 40);
    hash_off = ch_rd32(ld + 44);
    pow = ch_rd32(ld + 48);
    nexp = ch_rd32(ld + 52);
    if (pow > 16)
        ch_die("export hash table power %u is implausible", (unsigned)pow);
    nslots = 1u << pow;
    if ((uint64_t)nl * 24 + (uint64_t)ni * 4 + (uint64_t)nrel * 12 + 56 > packed)
        ch_die("loader tables run past the end of the loader section");
    libs_end = 56 + 24 * (size_t)nl;
    imps_end = libs_end + 4 * (size_t)ni;
    if (rel_off != imps_end + 12 * (size_t)nrel || str_off < rel_off || hash_off < str_off ||
        hash_off > packed || (uint64_t)hash_off + 4 * (uint64_t)nslots + 14 * (uint64_t)nexp != packed)
        ch_die("unexpected loader section layout");
    keys_off = (size_t)hash_off + 4 * (size_t)nslots;
    syms_off = keys_off + 4 * (size_t)nexp;
    strs = ld + str_off;
    strs_len = hash_off - str_off;
    rel_len = str_off - rel_off;
    for (k = 0; k < nrel; k++) {
        size_t h = imps_end + 12 * k;
        if (ch_rd16(ld + h) == data_i) {
            data_hdr = h;
            data_block_end = (size_t)ch_rd32(ld + h + 8) + 2 * (size_t)ch_rd32(ld + h + 4);
        }
    }

    /* the new exports */
    n_new = n_alias + n_names;
    nw = (xp_new *)ch_xmalloc_array(n_new ? n_new : 1, sizeof *nw);
    for (k = 0; k < n_alias; k++) {
        size_t l, hits = 0, want = strlen(aliases[k].import_name);
        lo_check_ascii(aliases[k].name, "symbol name");
        for (l = 0; l < nl; l++) {
            const uint8_t *e = ld + 56 + 24 * l;
            uint32_t no = ch_rd32(e), count = ch_rd32(e + 12), first = ch_rd32(e + 16), m;
            if (memcmp(xp_name_at(strs, strs_len, no, strlen(lib) + 1), lib, strlen(lib) + 1) != 0)
                continue;
            if (first > ni || count > ni - first)
                ch_die("import library entry runs past the imported symbols");
            for (m = first; m < first + count; m++) {
                uint32_t sym = ch_rd32(ld + libs_end + 4 * (size_t)m), o = sym & 0xFFFFFFu;
                if (o < strs_len && want + 1 <= strs_len - o &&
                    memcmp(strs + o, aliases[k].import_name, want + 1) == 0) {
                    hits++;
                    nw[k].cls = (sym >> 24) & 0x0Fu;
                    nw[k].value = m;
                }
            }
        }
        if (hits != 1)
            ch_die("%s is not imported exactly once from %s", aliases[k].import_name, lib);
        nw[k].name = aliases[k].name;
        nw[k].section = 0xFFFDu; /* section -3: re-export of an import */
    }

    ch_buf_init(&code_body);
    ch_buf_init(&data_body);
    if (n_names) {
        uint32_t code_off;
        size_t h = sec[code_i].hdr, dh = sec[data_i].hdr;
        ch_buf image;

        if (code_len == 0 || (code_len & 3u))
            ch_die("new code must be a non-empty multiple of 4 bytes");
        if (ch_rd32(pef + h + 8) != sec[code_i].packed || ch_rd32(pef + h + 12) != sec[code_i].packed)
            ch_die("unexpected code section sizes");
        ch_buf_put(&code_body, sec[code_i].body, sec[code_i].packed);
        ch_buf_align(&code_body, 4);
        code_off = (uint32_t)code_body.len;
        ch_buf_put(&code_body, code, code_len);

        data_total = ch_rd32(pef + dh + 8);
        data_unp = ch_rd32(pef + dh + 12);
        if (data_unp > data_total || data_total > 0x1000000u)
            ch_die("unexpected data section sizes");
        if (!data_hdr || data_block_end != rel_len)
            ch_die("the data section's relocations are not the last relocation block");
        /* the packed stream stays; zero bytes up to the vector (the old zero-filled tail included), then
         * the vector's two words as one block copy */
        tvect_off = (data_total + 3u) & ~3u;
        ch_buf_put(&data_body, sec[data_i].body, sec[data_i].packed);
        if (tvect_off > data_unp)
            pidata_op(&data_body, 0, tvect_off - data_unp);
        pidata_op(&data_body, 1, 8);
        ch_buf_u32(&data_body, code_off);
        ch_buf_u32(&data_body, 0);
        /* the new stream must give the old image followed by the vector */
        ch_buf_init(&image);
        ch_pef_unpack_pidata(data_body.p, data_body.len, (size_t)tvect_off + 8, &image);
        if (ch_rd32(image.p + tvect_off) != code_off || ch_rd32(image.p + tvect_off + 4) != 0)
            ch_die("the data section did not take the transition vector");
        ch_buf_free(&image);
        for (k = 0; k < n_names; k++) {
            xp_new *x = &nw[n_alias + k];
            lo_check_ascii(names[k], "symbol name");
            x->name = names[k];
            x->cls = CH_PEF_TVECT_SYMBOL;
            x->value = tvect_off;
            x->section = (uint16_t)data_i;
        }
    }

    /* names: refuse duplicates, then append */
    new_key = (uint32_t *)ch_xmalloc_array(n_new ? n_new : 1, sizeof *new_key);
    new_name_off = (uint32_t *)ch_xmalloc_array(n_new ? n_new : 1, sizeof *new_name_off);
    ch_buf_init(&new_strs);
    ch_buf_put(&new_strs, strs, strs_len);
    for (k = 0; k < n_new; k++) {
        size_t nlen = strlen(nw[k].name), j;
        new_key[k] = ch_pef_hash_word((const uint8_t *)nw[k].name, nlen);
        for (j = 0; j < nexp; j++) {
            if (ch_rd32(ld + keys_off + 4 * j) == new_key[k]) {
                uint32_t no = ch_rd32(ld + syms_off + 10 * j) & 0xFFFFFFu;
                if (memcmp(xp_name_at(strs, strs_len, no, nlen), nw[k].name, nlen) == 0)
                    ch_die("%s is already exported", nw[k].name);
            }
        }
        for (j = 0; j < k; j++)
            if (strcmp(nw[j].name, nw[k].name) == 0)
                ch_die("%s is already exported", nw[k].name);
        new_name_off[k] = (uint32_t)new_strs.len;
        ch_buf_put(&new_strs, nw[k].name, nlen + 1);
    }

    /* group the exports (old, then new) by hash slot, stable inside a slot */
    n_all = (size_t)nexp + n_new;
    slot_of = (uint32_t *)ch_xmalloc_array(n_all ? n_all : 1, sizeof *slot_of);
    order = (uint32_t *)ch_xmalloc_array(n_all ? n_all : 1, sizeof *order);
    cnt = (uint32_t *)ch_xmalloc_array(nslots, sizeof *cnt);
    start = (uint32_t *)ch_xmalloc_array(nslots, sizeof *start);
    memset(cnt, 0, (size_t)nslots * sizeof *cnt);
    for (k = 0; k < n_all; k++) {
        uint32_t key = k < nexp ? ch_rd32(ld + keys_off + 4 * k) : new_key[k - nexp];
        slot_of[k] = ch_pef_hash_index(key, pow);
        cnt[slot_of[k]]++;
    }
    for (s = 0, w = 0; s < nslots; s++) {
        start[s] = w;
        w += cnt[s];
    }
    for (k = 0; k < n_all; k++)
        order[start[slot_of[k]]++] = (uint32_t)k;
    for (s = 0, w = 0; s < nslots; s++) {
        start[s] = w;
        w += cnt[s];
    }

    /* the new loader */
    ins_at = n_names ? data_block_end : rel_len;
    ch_buf_init(&loader);
    ch_buf_put(&loader, ld, 36);
    ch_buf_u32(&loader, rel_off);
    ch_buf_u32(&loader, 0); /* string table and hash table offsets: filled in below */
    ch_buf_u32(&loader, 0);
    ch_buf_u32(&loader, pow);
    ch_buf_u32(&loader, nexp + (uint32_t)n_new);
    ch_buf_put(&loader, ld + 56, rel_off - 56);
    if (n_names)
        ch_wr32(loader.p + data_hdr + 4, ch_rd32(loader.p + data_hdr + 4) + 4);
    ch_buf_put(&loader, ld + rel_off, ins_at);
    if (n_names) {
        uint16_t set[2];
        if (ch_pef_enc_set_position(tvect_off, set) != 0)
            ch_die("the transition vector's offset does not fit RelocSetPosition");
        ch_buf_u16(&loader, set[0]);
        ch_buf_u16(&loader, set[1]);
        ch_buf_u16(&loader, (uint16_t)(0x6600u | code_i)); /* RelocSmBySection: the code address */
        ch_buf_u16(&loader, (uint16_t)(0x6600u | data_i)); /* RelocSmBySection: the data address */
    }
    ch_wr32(loader.p + 40, (uint32_t)loader.len);
    ch_buf_put(&loader, new_strs.p, new_strs.len);
    if (adding)
        ch_buf_align(&loader, 4);
    ch_wr32(loader.p + 44, (uint32_t)loader.len);
    for (s = 0; s < nslots; s++) {
        if (ch_pef_enc_hash_slot(cnt[s], start[s], &w) != 0)
            ch_die("export hash slot %u: chain count or first index does not fit", (unsigned)s);
        ch_buf_u32(&loader, w);
    }
    for (k = 0; k < n_all; k++) {
        uint32_t o = order[k];
        ch_buf_u32(&loader, o < nexp ? ch_rd32(ld + keys_off + 4 * (size_t)o) : new_key[o - nexp]);
    }
    for (k = 0; k < n_all; k++) {
        uint32_t o = order[k];
        if (o < nexp) {
            ch_buf_put(&loader, ld + syms_off + 10 * (size_t)o, 10);
        } else {
            const xp_new *x = &nw[o - nexp];
            if (ch_pef_enc_symbol(x->cls, new_name_off[o - nexp], &w) != 0)
                ch_die("export symbol class or name offset does not fit its field");
            ch_buf_u32(&loader, w);
            ch_buf_u32(&loader, x->value);
            ch_buf_u16(&loader, x->section);
        }
    }

    sec[ld_i].body = loader.p;
    sec[ld_i].body_len = loader.len;
    if (n_names) {
        sec[code_i].body = code_body.p;
        sec[code_i].body_len = code_body.len;
        sec[data_i].body = data_body.p;
        sec[data_i].body_len = data_body.len;
    }
    xp_layout(pef, nsec, sec, out);
    if (n_names) {
        uint8_t *h = out->p + sec[code_i].hdr;
        ch_wr32(h + 8, (uint32_t)code_body.len);
        ch_wr32(h + 12, (uint32_t)code_body.len);
        h = out->p + sec[data_i].hdr;
        ch_wr32(h + 8, tvect_off + 8);
        ch_wr32(h + 12, tvect_off + 8);
    }
    /* loader total/unpacked sizes follow only when they equalled the packed size (D11E4 often has 0) */
    if (ch_rd32(pef + sec[ld_i].hdr + 8) == (uint32_t)packed)
        ch_wr32(out->p + sec[ld_i].hdr + 8, (uint32_t)loader.len);
    if (ch_rd32(pef + sec[ld_i].hdr + 12) == (uint32_t)packed)
        ch_wr32(out->p + sec[ld_i].hdr + 12, (uint32_t)loader.len);

    free(sec);
    free(nw);
    free(new_key);
    free(new_name_off);
    free(slot_of);
    free(order);
    free(cnt);
    free(start);
    ch_buf_free(&new_strs);
    ch_buf_free(&loader);
    ch_buf_free(&code_body);
    ch_buf_free(&data_body);
}

/* The unchanged container must come out of the builder byte for byte. */
static void xp_check_rebuild(const uint8_t *pef, size_t len)
{
    ch_buf ctl;

    xp_build(pef, len, NULL, NULL, 0, NULL, 0, NULL, 0, &ctl);
    if (ctl.len != len || memcmp(ctl.p, pef, len) != 0)
        ch_die("PEF: re-laying the container unchanged does not reproduce it; refusing to change it");
    ch_buf_free(&ctl);
}

void ch_pef_add_export_aliases(const uint8_t *pef, size_t len, const char *import_lib,
                               const ch_pef_alias *aliases, size_t n, ch_buf *out)
{
    lo_check_ascii(import_lib, "library name");
    xp_check_rebuild(pef, len);
    xp_build(pef, len, import_lib, aliases, n, NULL, 0, NULL, 0, out);
}

void ch_pef_add_local_function(const uint8_t *pef, size_t len, const uint8_t *code, size_t code_len,
                               const char *const *names, size_t n_names, ch_buf *out)
{
    if (n_names == 0)
        ch_die("a new function needs at least one export name");
    xp_check_rebuild(pef, len);
    xp_build(pef, len, NULL, NULL, 0, code, code_len, names, n_names, out);
}
