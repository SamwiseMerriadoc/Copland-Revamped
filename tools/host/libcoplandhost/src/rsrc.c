/* rsrc.c — libcoplandhost resource forks and MacBinary II (ADR-0009). */
#include "coplandhost/rsrc.h"

#include <stdlib.h>
#include <string.h>

void ch_rsrc_build(const ch_resource *res, size_t n, ch_buf *out)
{
    ch_buf data, tlist, refs;
    ch_buf_init(&data);
    ch_buf_init(&tlist);
    ch_buf_init(&refs);
    uint32_t *offs = (uint32_t *)ch_xmalloc((n ? n : 1) * sizeof *offs);
    for (size_t i = 0; i < n; i++) {
        offs[i] = (uint32_t)data.len;
        ch_buf_u32(&data, (uint32_t)res[i].len);
        ch_buf_put(&data, res[i].data, res[i].len);
    }
    /* distinct types in first-seen order */
    size_t *first = (size_t *)ch_xmalloc((n ? n : 1) * sizeof *first);
    size_t ntypes = 0;
    for (size_t i = 0; i < n; i++) {
        size_t k;
        for (k = 0; k < ntypes; k++)
            if (memcmp(res[first[k]].type, res[i].type, 4) == 0)
                break;
        if (k == ntypes)
            first[ntypes++] = i;
    }
    ch_buf_u16(&tlist, (uint16_t)(ntypes - 1)); /* 0xFFFF for an empty fork, as in Python's pack(">H", -1 & ...) */
    uint32_t reflist_base = 2u + 8u * (uint32_t)ntypes;
    for (size_t k = 0; k < ntypes; k++) {
        const char *t = res[first[k]].type;
        uint16_t members = 0;
        for (size_t i = 0; i < n; i++)
            members += memcmp(res[i].type, t, 4) == 0;
        ch_buf_put(&tlist, t, 4);
        ch_buf_u16(&tlist, (uint16_t)(members - 1));
        ch_buf_u16(&tlist, (uint16_t)(reflist_base + refs.len));
        for (size_t i = 0; i < n; i++) {
            if (memcmp(res[i].type, t, 4) != 0)
                continue;
            ch_buf_u16(&refs, (uint16_t)res[i].id);
            ch_buf_u16(&refs, 0xFFFFu);
            ch_buf_u32(&refs, offs[i] & 0xFFFFFFu);
            ch_buf_u32(&refs, 0);
        }
    }
    const uint32_t doff = 256;
    uint32_t map_len = 28u + (uint32_t)tlist.len + (uint32_t)refs.len;
    ch_buf_init(out);
    /* header */
    ch_buf_u32(out, doff);
    ch_buf_u32(out, doff + (uint32_t)data.len);
    ch_buf_u32(out, (uint32_t)data.len);
    ch_buf_u32(out, map_len);
    ch_buf_zero(out, 240);
    ch_buf_put(out, data.p, data.len);
    /* map: copy of the header, handle, file ref, attributes, type-list and name-list offsets */
    ch_buf_put(out, out->p, 16);
    ch_buf_u32(out, 0);
    ch_buf_u16(out, 0);
    ch_buf_u16(out, 0);
    ch_buf_u16(out, 28);
    ch_buf_u16(out, (uint16_t)map_len);
    ch_buf_put(out, tlist.p, tlist.len);
    ch_buf_put(out, refs.p, refs.len);
    ch_buf_free(&data);
    ch_buf_free(&tlist);
    ch_buf_free(&refs);
    free(offs);
    free(first);
}

uint16_t ch_crc_ccitt(const uint8_t *data, size_t len)
{
    uint16_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
    return crc;
}

int ch_macbinary2(const char *name, const char type[4], const char creator[4], const uint8_t *data, size_t dlen,
                  const uint8_t *rsrc, size_t rlen, ch_buf *out)
{
    size_t nlen = strlen(name);
    if (nlen < 1 || nlen > 31)
        return -1;
    uint8_t h[128];
    memset(h, 0, sizeof h);
    h[1] = (uint8_t)nlen;
    memcpy(h + 2, name, nlen);
    memcpy(h + 65, type, 4);
    memcpy(h + 69, creator, 4);
    ch_wr32(h + 83, (uint32_t)dlen);
    ch_wr32(h + 87, (uint32_t)rlen);
    h[122] = h[123] = 129; /* MacBinary II version / minimum version */
    ch_wr16(h + 124, ch_crc_ccitt(h, 124));
    ch_buf_init(out);
    ch_buf_put(out, h, sizeof h);
    ch_buf_put(out, data, dlen);
    ch_buf_align(out, 128);
    ch_buf_put(out, rsrc, rlen);
    ch_buf_align(out, 128);
    return 0;
}

/* ---------- reading (WSS, ADR-0012) ---------- */

/* The type list of a resource fork: *tl = its offset in fork, *ntypes, *doff = data area offset.
 * 0, or -1 when a header or map field points outside the fork. */
static int rsrc_map(const uint8_t *f, size_t len, size_t *tl, unsigned *ntypes, size_t *doff, size_t *dlen)
{
    if (len < 16)
        return -1;
    uint32_t d_off = ch_rd32(f), m_off = ch_rd32(f + 4), d_len = ch_rd32(f + 8), m_len = ch_rd32(f + 12);
    if ((uint64_t)d_off + d_len > len || (uint64_t)m_off + m_len > len || m_len < 30)
        return -1;
    const uint8_t *m = f + m_off;
    size_t t_off = (size_t)m_off + ch_rd16(m + 24);
    if (t_off + 2 > (size_t)m_off + m_len)
        return -1;
    unsigned n = (ch_rd16(f + t_off) + 1u) & 0xFFFFu; /* count-1; 0xFFFF means no types */
    if ((uint64_t)t_off + 2 + 8ull * n > (uint64_t)m_off + m_len)
        return -1;
    *tl = t_off;
    *ntypes = n;
    *doff = d_off;
    *dlen = d_len;
    return 0;
}

/* Walk the references of one type: count them and sum their lengths (match_id 0), or find want_id
 * (match_id 1: 1 with *out / *out_len set, or 0). -1 when malformed. */
static long rsrc_walk(const uint8_t *f, size_t len, const char type[4], int16_t want_id, int match_id,
                      const uint8_t **out, size_t *out_len, size_t *total)
{
    size_t tl, doff, dlen;
    unsigned ntypes;
    if (len == 0)
        return 0;
    if (rsrc_map(f, len, &tl, &ntypes, &doff, &dlen) != 0)
        return -1;
    long count = 0;
    size_t sum = 0;
    for (unsigned i = 0; i < ntypes; i++) {
        const uint8_t *te = f + tl + 2 + 8u * i;
        if (memcmp(te, type, 4) != 0)
            continue;
        unsigned nrefs = ch_rd16(te + 4) + 1u;
        size_t r_off = tl + ch_rd16(te + 6);
        if ((uint64_t)r_off + 12ull * nrefs > len)
            return -1;
        for (unsigned k = 0; k < nrefs; k++) {
            const uint8_t *ref = f + r_off + 12u * k;
            uint32_t off = ch_rd32(ref + 4) & 0xFFFFFFu;
            if ((uint64_t)off + 4 > dlen)
                return -1;
            uint32_t body = ch_rd32(f + doff + off);
            if ((uint64_t)off + 4 + body > dlen)
                return -1;
            count++;
            sum += body;
            if (match_id && (int16_t)ch_rd16(ref) == want_id) {
                *out = f + doff + off + 4;
                *out_len = body;
                return 1;
            }
        }
    }
    if (total)
        *total = sum;
    return match_id ? 0 : count;
}

int ch_rsrc_get(const uint8_t *fork, size_t len, const char type[4], int16_t id, const uint8_t **data,
                size_t *dlen)
{
    const uint8_t *p = NULL;
    size_t n = 0;
    long r = rsrc_walk(fork, len, type, id, 1, &p, &n, NULL);
    if (r == 1) {
        *data = p;
        *dlen = n;
    }
    return (int)r;
}

long ch_rsrc_count(const uint8_t *fork, size_t len, const char type[4], size_t *total)
{
    size_t sum = 0;
    long r = rsrc_walk(fork, len, type, 0, 0, NULL, NULL, &sum);
    if (total)
        *total = r > 0 ? sum : 0;
    return r;
}

/* 'cfrg' 0 (WSS step 0c, 2026-12-20). Header: 32 bytes, member count at 30 (UInt16). Member: architecture
 * (0), currentVersion (8), oldDefVersion (12), usage (22), where (23), offset (24), length (28),
 * memberSize (40), name Str63 (42). Every member must fit its memberSize and the resource. */
int ch_cfrg_read(const uint8_t *fork, size_t len, ch_cfrg_member **out, size_t *n_out)
{
    const uint8_t *b = NULL;
    size_t blen = 0;
    *out = NULL;
    *n_out = 0;
    int got = ch_rsrc_get(fork, len, "cfrg", 0, &b, &blen);
    if (got <= 0)
        return got;
    if (blen < 32)
        return -1;
    unsigned n = ch_rd16(b + 30);
    ch_cfrg_member *m = (ch_cfrg_member *)ch_xmalloc_array(n ? n : 1, sizeof *m);
    size_t p = 32;
    for (unsigned i = 0; i < n; i++) {
        if (p + 43 > blen) {
            free(m);
            return -1;
        }
        unsigned size = ch_rd16(b + p + 40), nl = b[p + 42];
        /* The last member's memberSize is not needed to find another member, and Graphing Calculator
         * 1.0b13 (1993 SDK) has 0x6B7E there, yet D11E4 starts it: for the last member only, a bad size
         * stands for the member's own length (43 + name). */
        if (i + 1 == n && nl <= 63 && p + 43u + nl <= blen && (size < 43u + nl || p + size > blen))
            size = 43u + nl;
        if (nl > 63 || size < 43u + nl || p + size > blen) {
            free(m);
            return -1;
        }
        ch_cfrg_member *e = &m[i];
        memcpy(e->arch, b + p, 4);
        e->current_version = ch_rd32(b + p + 8);
        e->old_def_version = ch_rd32(b + p + 12);
        e->usage = b[p + 22];
        e->where = b[p + 23];
        e->offset = ch_rd32(b + p + 24);
        e->length = ch_rd32(b + p + 28);
        e->name_len = nl;
        memcpy(e->name, b + p + 43, nl);
        e->name[nl] = '\0';
        p += size;
    }
    *out = m;
    *n_out = n;
    return 1;
}
