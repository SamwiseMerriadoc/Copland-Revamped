/* pcv_mem.c: memory, chunked arrays, byte order and the source device. See include/copland/pc_volume.h. */
#include "pcv_internal.h"

void pcv_zero(void *p, uint32_t n)
{
    volatile uint8_t *d = (volatile uint8_t *)p; /* keeps the compiler from calling memset */
    while (n-- > 0u)
        *d++ = 0;
}

void pcv_copy(void *d, const void *s, uint32_t n)
{
    volatile uint8_t *to = (volatile uint8_t *)d; /* and from calling memcpy */
    const uint8_t *from = (const uint8_t *)s;
    while (n-- > 0u)
        *to++ = *from++;
}

void *pcv_alloc(pcv_volume *v, uint32_t n)
{
    void *p = v->al.alloc(v->al.ctx, n);

    if (p != NULL) {
        pcv_zero(p, n);
        v->mem += n;
        if (v->mem > v->mem_peak)
            v->mem_peak = v->mem;
    }
    return p;
}

void pcv_free(pcv_volume *v, void *p, uint32_t n)
{
    if (p != NULL) {
        v->al.free(v->al.ctx, p);
        v->mem -= n;
    }
}

void pcv_vec_init(pcv_vec *a, uint32_t elem, uint32_t shift)
{
    pcv_zero(a, (uint32_t)sizeof *a);
    a->elem = elem;
    a->shift = shift;
}

void *pcv_vec_at(const pcv_vec *a, uint32_t i)
{
    return a->chunk[i >> a->shift] + (i & ((1u << a->shift) - 1u)) * a->elem;
}

void *pcv_vec_push(pcv_volume *v, pcv_vec *a)
{
    uint8_t *e;

    if ((a->n >> a->shift) >= a->chunks) {
        if (a->chunks == a->cap) {
            uint32_t cap = a->cap != 0u ? a->cap * 2u : 8u;
            uint8_t **t = (uint8_t **)pcv_alloc(v, cap * (uint32_t)sizeof *t);
            if (t == NULL)
                return NULL;
            pcv_copy(t, a->chunk, a->chunks * (uint32_t)sizeof *t);
            pcv_free(v, a->chunk, a->cap * (uint32_t)sizeof *t);
            a->chunk = t;
            a->cap = cap;
        }
        a->chunk[a->chunks] = (uint8_t *)pcv_alloc(v, a->elem << a->shift);
        if (a->chunk[a->chunks] == NULL)
            return NULL;
        a->chunks++;
    }
    e = (uint8_t *)pcv_vec_at(a, a->n++);
    pcv_zero(e, a->elem);
    return e;
}

void pcv_vec_free(pcv_volume *v, pcv_vec *a)
{
    uint32_t i;

    for (i = 0; i < a->chunks; i++)
        pcv_free(v, a->chunk[i], a->elem << a->shift);
    pcv_free(v, a->chunk, a->cap * (uint32_t)sizeof *a->chunk);
    a->chunk = NULL;
    a->chunks = a->cap = a->n = 0;
}

int pcv_units_read(pcv_volume *v, uint32_t unit, uint32_t count, void *buf)
{
    uint8_t *out = (uint8_t *)buf;
    uint32_t per = v->dev.block_size / PCV_UNIT;

    if (unit > v->units || count > v->units - unit)
        return PCV_E_IO; /* never past the end of the source */
    while (count > 0u) {
        uint32_t block = unit / per, within = unit % per, n;

        if (within == 0u && count >= per) {
            n = count / per;
            if (v->dev.read(v->dev.ctx, block, n, out) != 0)
                return PCV_E_IO;
            n *= per;
        } else {
            n = per - within;
            if (n > count)
                n = count;
            if (v->dev.read(v->dev.ctx, block, 1, v->devbounce) != 0)
                return PCV_E_IO;
            pcv_copy(out, v->devbounce + within * PCV_UNIT, n * PCV_UNIT);
        }
        unit += n;
        count -= n;
        out += n * PCV_UNIT;
    }
    return PCV_OK;
}

uint32_t pcv_le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

uint32_t pcv_le32(const uint8_t *p)
{
    return pcv_le16(p) | (pcv_le16(p + 2) << 16);
}

uint32_t pcv_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

void pcv_put16(uint8_t *p, uint32_t x)
{
    p[0] = (uint8_t)(x >> 8);
    p[1] = (uint8_t)x;
}

void pcv_put32(uint8_t *p, uint32_t x)
{
    pcv_put16(p, x >> 16);
    pcv_put16(p + 2, x & 0xFFFFu);
}
