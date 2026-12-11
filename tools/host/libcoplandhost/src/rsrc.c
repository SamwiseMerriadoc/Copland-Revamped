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
