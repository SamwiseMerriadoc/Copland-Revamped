/* tpi_msg.c -- see tpi_msg.h.  Freestanding C99. */
#include <string.h>

#include "tpi_msg.h"

size_t tpi_blklen(const tpi_mblk *mp)
{
    return (mp != NULL && mp->b_wptr >= mp->b_rptr) ? (size_t)(mp->b_wptr - mp->b_rptr) : 0u;
}

size_t tpi_msglen(const tpi_mblk *mp)
{
    size_t n = 0;
    for (; mp != NULL; mp = mp->b_cont) n += tpi_blklen(mp);
    return n;
}

static int is_ctl(const tpi_mblk *mp) { return mp->db_type == TPI_M_PROTO || mp->db_type == TPI_M_PCPROTO; }

size_t tpi_ctllen(const tpi_mblk *mp)
{
    size_t n = 0;
    for (; mp != NULL && is_ctl(mp); mp = mp->b_cont) n += tpi_blklen(mp);
    return n;
}

int tpi_data_only(const tpi_mblk *mp)
{
    while (mp != NULL && is_ctl(mp)) mp = mp->b_cont;
    for (; mp != NULL; mp = mp->b_cont) if (mp->db_type != TPI_M_DATA) return 0;
    return 1;
}

size_t tpi_copy_ctl(const tpi_mblk *mp, size_t off, void *dst, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    size_t done = 0;
    for (; mp != NULL && is_ctl(mp) && done < n; mp = mp->b_cont) {
        size_t bl = tpi_blklen(mp), take;
        if (off >= bl) { off -= bl; continue; }
        take = bl - off;
        if (take > n - done) take = n - done;
        memcpy(d + done, mp->b_rptr + off, take);
        done += take; off = 0;
    }
    return done;
}

size_t tpi_datalen(const tpi_mblk *mp)
{
    size_t n = 0;
    while (mp != NULL && is_ctl(mp)) mp = mp->b_cont;
    for (; mp != NULL; mp = mp->b_cont) n += tpi_blklen(mp);
    return n;
}

size_t tpi_copy_data(const tpi_mblk *mp, size_t off, void *dst, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    size_t done = 0;
    while (mp != NULL && is_ctl(mp)) mp = mp->b_cont;
    for (; mp != NULL && done < n; mp = mp->b_cont) {
        size_t bl = tpi_blklen(mp), take;
        if (off >= bl) { off -= bl; continue; }
        take = bl - off;
        if (take > n - done) take = n - done;
        memcpy(d + done, mp->b_rptr + off, take);
        done += take; off = 0;
    }
    return done;
}

void tpi_trim_data(const tpi_mem *mem, tpi_mblk **head, size_t n)
{
    tpi_mblk *prev = NULL, *b = *head;
    while (b != NULL && n > 0) {
        size_t bl;
        if (is_ctl(b)) { prev = b; b = b->b_cont; continue; }
        bl = tpi_blklen(b);
        if (bl > n) { b->b_rptr += n; return; }
        n -= bl;
        {   /* the whole block is gone: unlink and free it (an M_DATA block is never the head while control blocks exist; if the head is data, the head moves) */
            tpi_mblk *next = b->b_cont;
            if (prev != NULL) prev->b_cont = next; else *head = next;
            b->b_cont = NULL;
            mem->freeb(mem->ctx, b);
            b = next;
        }
    }
}

void tpi_freemsg(const tpi_mem *mem, tpi_mblk *mp)
{
    while (mp != NULL) {
        tpi_mblk *next = mp->b_cont;
        mp->b_cont = NULL;
        mem->freeb(mem->ctx, mp);
        mp = next;
    }
}

tpi_mblk *tpi_alloc_zeroed(const tpi_mem *mem, size_t size, uint8_t type)
{
    tpi_mblk *mp = mem->allocb(mem->ctx, size, type);
    if (mp == NULL) return NULL;
    mp->b_next = NULL; mp->b_cont = NULL; mp->db_type = type;
    mp->b_rptr = mp->db_base;
    memset(mp->db_base, 0, size);
    mp->b_wptr = mp->db_base + size;
    return mp;
}
