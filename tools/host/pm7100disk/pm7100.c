/* pm7100.c — pm7100disk: see pm7100.h. C99 on libcoplandhost's byte access; no file I/O. */
#include "pm7100.h"

#include "coplandhost/rsrc.h"

#include <stdlib.h>
#include <string.h>

#define BLK PM7100_BLOCK
#define MAP_MAX 63u                  /* partition map entries looked at (blocks 1-63) */
#define DDM_MAX_DRIVERS 61u          /* (512 - 18) / 8 */
#define DRIVER_MAX_BLOCKS 0x10000u   /* 32 MB: far above any Apple disk driver */
#define MB 0x100000u

/* ------------------------------------------------------------------ partition map */

static int is_pm(const uint8_t *e)
{
    return e[0] == 'P' && e[1] == 'M';
}

static int pm_type_is(const uint8_t *e, const char *type)
{
    size_t n = strlen(type);
    return n < 32 && memcmp(e + 48, type, n) == 0 && e[48 + n] == 0;
}

/* The entries are blocks 1..n of disk; returns n (0 when block 1 is no entry). */
static unsigned map_count(const uint8_t *disk, size_t len)
{
    unsigned n = 0;
    while (n < MAP_MAX && (size_t)(n + 2u) * BLK <= len && is_pm(disk + (size_t)(n + 1u) * BLK))
        n++;
    return n;
}

const char *pm7100_add_drivers(ch_buf *img, const uint8_t *ref_head, size_t head_len, pm7100_read_fn read,
                               void *ctx)
{
    uint32_t desc_blk[DDM_MAX_DRIVERS], old_start[MAP_MAX], new_start[MAP_MAX];
    uint16_t desc_size[DDM_MAX_DRIVERS], desc_type[DDM_MAX_DRIVERS];
    uint8_t *entries;
    size_t first_len = img->len;
    unsigned n_ent, n_ref, n_drv = 0, n_desc, capacity = 0, i, k;
    uint32_t next;

    if (img->len < 2u * BLK || img->len % BLK != 0 || img->len / BLK > 0x7FFFFFFFu)
        return "the Copland image is not a whole number of 512-byte blocks";
    if (img->p[0] != 'E' || img->p[1] != 'R')
        return "the Copland image has no driver descriptor map (block 0)";
    if (head_len < (size_t)(MAP_MAX + 1u) * BLK || ref_head[0] != 'E' || ref_head[1] != 'R')
        return "the Mac OS 7.5.5 disk has no driver descriptor map (block 0)";
    n_ent = map_count(img->p, img->len);
    if (n_ent == 0)
        return "the Copland image has no partition map";
    for (i = 1; i <= n_ent; i++) {
        const uint8_t *e = img->p + (size_t)i * BLK;
        if (pm_type_is(e, "Apple_Driver43"))
            return "the Copland image already has a driver partition (is it a 7100 image?)";
        if (pm_type_is(e, "Apple_partition_map") && ch_rd32(e + 8) == 1)
            capacity = ch_rd32(e + 12) < MAP_MAX ? (unsigned)ch_rd32(e + 12) : MAP_MAX;
    }
    if (capacity == 0)
        return "the Copland image's partition map does not describe itself";

    n_desc = ch_rd16(ref_head + 16);
    if (n_desc == 0 || n_desc > DDM_MAX_DRIVERS)
        return "the Mac OS 7.5.5 disk lists no usable driver in block 0";
    for (i = 0; i < n_desc; i++) {
        desc_blk[i] = ch_rd32(ref_head + 18 + 8u * i);
        desc_size[i] = ch_rd16(ref_head + 22 + 8u * i);
        desc_type[i] = ch_rd16(ref_head + 24 + 8u * i);
    }

    n_ref = map_count(ref_head, head_len);
    entries = (uint8_t *)ch_xmalloc((size_t)MAP_MAX * BLK);
    next = (uint32_t)(img->len / BLK);
    for (i = 1; i <= n_ref; i++) {
        const uint8_t *e = ref_head + (size_t)i * BLK;
        uint32_t start, count;
        size_t bytes;
        if (!pm_type_is(e, "Apple_Driver43"))
            continue;
        start = ch_rd32(e + 8);
        count = ch_rd32(e + 12);
        if (count == 0 || count > DRIVER_MAX_BLOCKS || start <= n_ref) {
            free(entries);
            return "a driver partition of the Mac OS 7.5.5 disk has an impossible position or size";
        }
        if (n_ent + n_drv >= capacity || (size_t)(n_ent + n_drv + 2u) * BLK > first_len) {
            free(entries);
            return "the Copland image's partition map has no room for the driver partitions";
        }
        bytes = (size_t)count * BLK;
        ch_buf_reserve(img, bytes);
        if (read(ctx, (uint64_t)start * BLK, img->p + img->len, bytes) != 0) {
            free(entries);
            return "a driver partition runs past the end of the Mac OS 7.5.5 disk";
        }
        img->len += bytes;
        memcpy(entries + (size_t)n_drv * BLK, e, BLK);
        ch_wr32(entries + (size_t)n_drv * BLK + 8, next);
        old_start[n_drv] = start;
        new_start[n_drv] = next;
        next += count;
        n_drv++;
    }
    if (n_drv == 0) {
        free(entries);
        return "the Mac OS 7.5.5 disk has no Apple_Driver43 partition";
    }
    memcpy(img->p + (size_t)(n_ent + 1u) * BLK, entries, (size_t)n_drv * BLK);
    free(entries);
    for (i = 1; i <= n_ent + n_drv; i++)
        ch_wr32(img->p + (size_t)i * BLK + 4, n_ent + n_drv);

    ch_wr32(img->p + 4, next); /* sbBlkCount */
    ch_wr16(img->p + 16, (uint16_t)n_desc);
    for (i = 0; i < n_desc; i++) {
        for (k = 0; k < n_drv && old_start[k] != desc_blk[i]; k++)
            ;
        if (k == n_drv)
            return "block 0 of the Mac OS 7.5.5 disk names a driver outside its driver partitions";
        ch_wr32(img->p + 18 + 8u * i, new_start[k]);
        ch_wr16(img->p + 22 + 8u * i, desc_size[i]);
        ch_wr16(img->p + 24 + 8u * i, desc_type[i]);
    }
    return NULL;
}

/* ------------------------------------------------------------------ resource forks */

typedef struct {
    uint8_t type[4];
    uint16_t id;
    uint8_t attrs;
    const uint8_t *name; /* Pascal string, or NULL */
    const uint8_t *data;
    uint32_t len;
} res_ent;

typedef struct {
    res_ent *r;
    size_t n, cap;
    uint16_t attrs; /* of the resource map */
} res_list;

static void res_push(res_list *l, const res_ent *e)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? 2 * l->cap : 64;
        l->r = (res_ent *)ch_xrealloc(l->r, l->cap * sizeof *l->r);
    }
    l->r[l->n++] = *e;
}

/* All resources of the fork, in the order of the type list and its reference lists. */
static const char *res_parse(const uint8_t *f, size_t len, res_list *out)
{
    static const char *const bad = "a resource fork is damaged";
    uint32_t doff, moff, dlen, mlen;
    const uint8_t *m, *d;
    size_t tl, nl;
    unsigned nt, i, k;

    memset(out, 0, sizeof *out);
    if (len < 16)
        return bad;
    doff = ch_rd32(f);
    moff = ch_rd32(f + 4);
    dlen = ch_rd32(f + 8);
    mlen = ch_rd32(f + 12);
    if (doff > len || dlen > len - doff || moff > len || mlen > len - moff || mlen < 30)
        return bad;
    m = f + moff;
    d = f + doff;
    out->attrs = ch_rd16(m + 22);
    tl = ch_rd16(m + 24);
    nl = ch_rd16(m + 26);
    if (tl + 2 > mlen || nl > mlen)
        return bad;
    nt = (ch_rd16(m + tl) + 1u) & 0xFFFFu;
    if (tl + 2 + (size_t)nt * 8 > mlen)
        return bad;
    for (i = 0; i < nt; i++) {
        const uint8_t *te = m + tl + 2 + (size_t)i * 8;
        unsigned count = ch_rd16(te + 4) + 1u;
        size_t refs = tl + ch_rd16(te + 6);
        if (refs + (size_t)count * 12 > mlen || out->n + count > 0x4000u)
            return bad;
        for (k = 0; k < count; k++) {
            const uint8_t *ref = m + refs + (size_t)k * 12;
            uint16_t name_off = ch_rd16(ref + 2);
            uint32_t off = ch_rd32(ref + 4) & 0xFFFFFFu;
            res_ent e;
            memcpy(e.type, te, 4);
            e.id = ch_rd16(ref);
            e.attrs = ref[4];
            e.name = NULL;
            if (name_off != 0xFFFF) {
                size_t at = nl + name_off;
                if (at >= mlen || at + 1 + m[at] > mlen)
                    return bad;
                e.name = m + at;
            }
            if (off > dlen || dlen - off < 4)
                return bad;
            e.len = ch_rd32(d + off);
            if (e.len > dlen - off - 4)
                return bad;
            e.data = d + off + 4;
            res_push(out, &e);
        }
    }
    return NULL;
}

static const res_ent *res_find(const res_list *l, const pm7100_want *w)
{
    size_t i;
    for (i = 0; i < l->n; i++)
        if (memcmp(l->r[i].type, w->type, 4) == 0 && l->r[i].id == (uint16_t)w->id)
            return &l->r[i];
    return NULL;
}

/* Header (16 bytes, then zeros to 256), data, map; resources grouped by type in order of first appearance. */
static const char *res_build(const res_list *l, ch_buf *out)
{
    ch_buf data, types, refs, names, map;
    uint8_t *done = (uint8_t *)ch_xmalloc(l->n ? l->n : 1);
    size_t i, k, n_types = 0, type_bytes;
    const char *err = NULL;
    uint8_t head[16];

    ch_buf_init(&data);
    ch_buf_init(&types);
    ch_buf_init(&refs);
    ch_buf_init(&names);
    ch_buf_init(&map);
    memset(done, 0, l->n);
    for (i = 0; i < l->n; i++) {
        for (k = 0; k < i && memcmp(l->r[k].type, l->r[i].type, 4) != 0; k++)
            ;
        if (k == i)
            n_types++;
    }
    type_bytes = 2 + 8 * n_types;
    for (i = 0; i < l->n && !err; i++) {
        size_t in_type = 0, first;
        if (done[i])
            continue;
        first = type_bytes + refs.len;
        for (k = i; k < l->n && !err; k++) {
            const res_ent *r = &l->r[k];
            if (done[k] || memcmp(r->type, l->r[i].type, 4) != 0)
                continue;
            done[k] = 1;
            in_type++;
            if (data.len > 0xFFFFFFu || names.len >= 0xFFFFu)
                err = "the new resource fork is too large";
            ch_buf_u16(&refs, r->id);
            ch_buf_u16(&refs, r->name ? (uint16_t)names.len : 0xFFFFu);
            ch_buf_u32(&refs, ((uint32_t)r->attrs << 24) | ((uint32_t)data.len & 0xFFFFFFu));
            ch_buf_u32(&refs, 0);
            if (r->name)
                ch_buf_put(&names, r->name, 1u + r->name[0]);
            ch_buf_u32(&data, r->len);
            ch_buf_put(&data, r->data, r->len);
        }
        if (first > 0xFFFFu)
            err = "the new resource fork is too large";
        ch_buf_put(&types, l->r[i].type, 4);
        ch_buf_u16(&types, (uint16_t)(in_type - 1));
        ch_buf_u16(&types, (uint16_t)first);
    }
    if (28 + type_bytes + refs.len > 0xFFFFu)
        err = "the new resource fork is too large";
    if (!err) {
        size_t map_len = 28 + 2 + types.len + refs.len + names.len;
        ch_wr32(head, 256);
        ch_wr32(head + 4, (uint32_t)(256 + data.len));
        ch_wr32(head + 8, (uint32_t)data.len);
        ch_wr32(head + 12, (uint32_t)map_len);
        ch_buf_put(&map, head, 16); /* the map starts with a copy of the header */
        ch_buf_zero(&map, 6);       /* next map handle, file reference */
        ch_buf_u16(&map, l->attrs);
        ch_buf_u16(&map, 28);
        ch_buf_u16(&map, (uint16_t)(28 + type_bytes + refs.len));
        ch_buf_u16(&map, (uint16_t)(n_types - 1));
        ch_buf_put(&map, types.p, types.len);
        ch_buf_put(&map, refs.p, refs.len);
        ch_buf_put(&map, names.p, names.len);
        ch_buf_init(out);
        ch_buf_put(out, head, 16);
        ch_buf_zero(out, 240);
        ch_buf_put(out, data.p, data.len);
        ch_buf_put(out, map.p, map.len);
    }
    ch_buf_free(&data);
    ch_buf_free(&types);
    ch_buf_free(&refs);
    ch_buf_free(&names);
    ch_buf_free(&map);
    free(done);
    return err;
}

const char *pm7100_rsrc_add(const uint8_t *fork, size_t len, const uint8_t *src, size_t src_len,
                            const pm7100_want *want, size_t n_want, ch_buf *out)
{
    res_list have, from;
    const char *err;
    size_t i;

    memset(&from, 0, sizeof from);
    err = res_parse(fork, len, &have);
    if (!err)
        err = res_parse(src, src_len, &from);
    for (i = 0; !err && i < n_want; i++) {
        const res_ent *r = res_find(&from, &want[i]);
        res_ent e;
        if (!r) {
            err = "the Mac OS 7.5.5 System lacks a resource that is needed ('itlc' 0, 'KCHR' 0)";
        } else if (!res_find(&have, &want[i])) {
            e = *r;
            e.attrs = (uint8_t)(e.attrs & ~0x04u);
            res_push(&have, &e);
        }
    }
    if (!err)
        err = res_build(&have, out);
    free(have.r);
    free(from.r);
    return err;
}

/* ------------------------------------------------------------------ 'nvrm' 0 */

#define NV_SIZE 0x800u
#define NV_LOAD_BASE 0x20u /* the fifth of the numbers at 0x10 */
#define NV_STRINGS 0x34u   /* ten (offset, length) pairs */
#define NV_N 10u
#define NV_NVRAMRC 8u
#define NV_BOOT_COMMAND 9u

static uint16_t nv_sum(const uint8_t *p)
{
    uint32_t a = 0;
    unsigned i;
    for (i = 0; i < NV_SIZE; i += 2)
        a += ch_rd16(p + i);
    return (uint16_t)((a + (a >> 16)) & 0xFFFFu);
}

const char *pm7100_set_nvram(uint8_t *fork, size_t len)
{
    const uint8_t *nv = NULL, *rc = NULL, *cmd = NULL, *lb = NULL;
    const uint8_t *str[NV_N];
    size_t nv_len = 0, rc_len = 0, cmd_len = 0, lb_len = 0, slen[NV_N];
    uint8_t p[NV_SIZE];
    char hex[17], *end;
    unsigned long base;
    unsigned i, here = NV_STRINGS + 4u * NV_N, top = NV_SIZE;
    uint16_t sum;

    if (ch_rsrc_get(fork, len, "nvrm", 0, &nv, &nv_len) != 1 || nv_len < NV_SIZE)
        return "the Mac OS Loader has no usable 'nvrm' 0";
    if (ch_rsrc_get(fork, len, "ofpt", -15, &rc, &rc_len) != 1 ||
        ch_rsrc_get(fork, len, "ofpt", -14, &cmd, &cmd_len) != 1 ||
        ch_rsrc_get(fork, len, "ofpt", 131, &lb, &lb_len) != 1)
        return "the Mac OS Loader lacks an 'ofpt' resource that is needed (-15, -14, 131)";
    if (nv[0] != 0x12 || nv[1] != 0x75 || nv[3] != 8)
        return "'nvrm' 0 does not hold an Open Firmware NVRAM partition";
    if (nv_sum(nv) != 0xFFFF)
        return "'nvrm' 0 has a wrong checksum";
    while (rc_len && rc[rc_len - 1] == 0)
        rc_len--;
    while (cmd_len && cmd[cmd_len - 1] == 0)
        cmd_len--;
    while (lb_len && lb[lb_len - 1] == 0)
        lb_len--;
    if (lb_len == 0 || lb_len >= sizeof hex)
        return "'ofpt' 131 is not a load address";
    memcpy(hex, lb, lb_len);
    hex[lb_len] = '\0';
    base = strtoul(hex, &end, 16);
    if (end == hex || *end != '\0' || base > 0xFFFFFFFFul)
        return "'ofpt' 131 is not a load address";

    memcpy(p, nv, NV_SIZE);
    for (i = 0; i < NV_N; i++) {
        unsigned o = ch_rd16(nv + NV_STRINGS + 4u * i), l = ch_rd16(nv + NV_STRINGS + 4u * i + 2u);
        if (o > NV_SIZE || l > NV_SIZE - o)
            return "'nvrm' 0 has a string outside its partition";
        str[i] = nv + o;
        slen[i] = l;
    }
    str[NV_NVRAMRC] = rc;
    slen[NV_NVRAMRC] = rc_len;
    str[NV_BOOT_COMMAND] = cmd;
    slen[NV_BOOT_COMMAND] = cmd_len;
    ch_wr32(p + NV_LOAD_BASE, (uint32_t)base);
    memset(p + here, 0, NV_SIZE - here);
    for (i = 0; i < NV_N; i++) {
        if (slen[i] >= top - here)
            return "the boot settings do not fit the NVRAM partition";
        top -= (unsigned)slen[i];
        memcpy(p + top, str[i], slen[i]);
        ch_wr16(p + NV_STRINGS + 4u * i, (uint16_t)top);
        ch_wr16(p + NV_STRINGS + 4u * i + 2u, (uint16_t)slen[i]);
    }
    ch_wr16(p + 6, (uint16_t)here);
    ch_wr16(p + 8, (uint16_t)top);
    ch_wr16(p + 4, 0);
    sum = nv_sum(p);
    ch_wr16(p + 4, (uint16_t)(~sum & 0xFFFFu));
    if (nv_sum(p) != 0xFFFF)
        return "the new NVRAM checksum does not verify";
    memcpy(fork + (nv - fork), p, NV_SIZE);
    return NULL;
}

/* ------------------------------------------------------------------ early pool (F-28) */

/* The two instructions of MemAllocators that pass the early buffer sizes, as offsets in its code section,
 * and their upper halves; the lower half is the size in units of 64 KB. */
static const uint32_t early_site[2] = { 0x440Cu, 0x442Cu };
static const uint32_t early_op[2] = { 0x3CC00000u, 0x3D400000u };

static const char *const mag_export[5] = {
    "ggDefaultGlobalSysAllocator", "ggKernelResidentBigBlockSpace", "ggKernelResidentPageSpace",
    "ggResidentBigBlockSpace", "ggResidentPageSpace"
};

/* pos[k] = fork offset of the value of export k. */
static const char *mag_exports(const uint8_t *b, size_t len, size_t pos[5])
{
    static const char *const bad = "MemAllocatorGlobals is damaged or not the expected fragment";
    uint32_t loader, str_off, hash_off, hash_power, count, i;
    uint64_t sym, str;
    unsigned seen = 0, k;

    if (len < 92 || memcmp(b, "Joy!peffpwpc", 12) != 0)
        return bad;
    loader = ch_rd32(b + 88);
    if (loader > len || len - loader < 56)
        return bad;
    str_off = ch_rd32(b + loader + 40);
    hash_off = ch_rd32(b + loader + 44);
    hash_power = ch_rd32(b + loader + 48);
    count = ch_rd32(b + loader + 52);
    if (hash_power > 20 || count != 5)
        return bad;
    str = (uint64_t)loader + str_off;
    sym = (uint64_t)loader + hash_off + ((uint64_t)4 << hash_power) + 4u * count;
    for (i = 0; i < count; i++) {
        uint64_t at = sym + 10u * i, name;
        if (at + 8 > len)
            return bad;
        name = str + (ch_rd32(b + at) & 0xFFFFFFu);
        for (k = 0; k < 5; k++) {
            size_t n = strlen(mag_export[k]);
            if (name + n <= len && memcmp(b + name, mag_export[k], n) == 0)
                break;
        }
        if (k == 5)
            return bad;
        pos[k] = (size_t)at + 4;
        seen |= 1u << k;
    }
    return seen == 0x1Fu ? NULL : bad;
}

const char *pm7100_early_pool(uint8_t *mag, size_t mag_len, uint8_t *ma, size_t ma_len, uint32_t krbb_mb,
                              uint32_t krp_mb)
{
    size_t pos[5];
    uint32_t off[5], old[4], size[4], code;
    const char *err;
    unsigned k;

    if (krbb_mb < 1 || krbb_mb > 15 || krp_mb < 1 || krp_mb > 15)
        return "early pool buffer sizes must be 1 to 15 MB";
    err = mag_exports(mag, mag_len, pos);
    if (err)
        return err;
    for (k = 0; k < 4; k++)
        off[k] = ch_rd32(mag + pos[k + 1]);
    off[4] = ch_rd32(mag + 48); /* total size of the first section */
    if (ch_rd32(mag + pos[0]) != 0 || off[0] != 8)
        return "the MemAllocatorGlobals layout is not recognized";
    for (k = 0; k < 4; k++) {
        if (off[k + 1] <= off[k] || (off[k + 1] - off[k]) % MB != 0 || (off[k + 1] - off[k]) / MB > 255)
            return "the MemAllocatorGlobals buffer sizes are not whole megabytes";
        old[k] = (off[k + 1] - off[k]) / MB;
    }
    if (ma_len < 64)
        return "MemAllocators is too short";
    code = ch_rd32(ma + 60); /* container offset of the first section */
    for (k = 0; k < 2; k++) {
        uint64_t at = (uint64_t)code + early_site[k];
        if (at + 4 > ma_len || ch_rd32(ma + at) != (early_op[k] | (old[k] * 16u)))
            return "MemAllocators does not pass the buffer sizes where expected";
    }
    size[0] = krbb_mb;
    size[1] = krp_mb;
    size[2] = old[2];
    size[3] = old[3];
    off[0] = 8;
    for (k = 0; k < 4; k++) {
        ch_wr32(mag + pos[k + 1], off[0]);
        off[0] += size[k] * MB;
    }
    ch_wr32(mag + 48, off[0]);
    for (k = 0; k < 2; k++)
        ch_wr32(ma + code + early_site[k], early_op[k] | (size[k] * 16u));
    return NULL;
}

/* ------------------------------------------------------------------ boot block and pmBootSize */

#define BOOT_SITE 0x1B0u
#define PM_BOOT_SIZE 96u

const char *pm7100_boot_fix(uint8_t *img, size_t len)
{
    unsigned n = map_count(img, len), i, hfs = 0, prep = 0;
    uint64_t at;
    uint16_t old;
    uint32_t size;
    uint8_t *e;

    for (i = 1; i <= n; i++) {
        e = img + (size_t)i * BLK;
        if (!hfs && pm_type_is(e, "Apple_HFS"))
            hfs = i;
        if (!prep && pm_type_is(e, "Apple_MacOSPrep"))
            prep = i;
    }
    if (!hfs || !prep)
        return "the image lacks an Apple_HFS or an Apple_MacOSPrep partition";
    at = (uint64_t)ch_rd32(img + (size_t)hfs * BLK + 8) * BLK + BOOT_SITE;
    if (at + 2 > len)
        return "the HFS partition starts outside the image";
    old = ch_rd16(img + at);
    if (old != 0x673C && old != 0x4E71)
        return "the HFS boot block is not the expected one";
    e = img + (size_t)prep * BLK;
    size = ch_rd32(e + PM_BOOT_SIZE);
    if (size != 0x121D && size != 0x121E)
        return "the Apple_MacOSPrep boot code size is not the expected one";
    ch_wr16(img + at, 0x4E71);
    ch_wr32(e + PM_BOOT_SIZE, 0x121E); /* includes the boot script's closing NUL */
    return NULL;
}

/* ------------------------------------------------------------------ extents overflow */

const char *pm7100_find_extents(const uint8_t *xt, size_t len, uint32_t cnid, uint8_t fork_type,
                                uint16_t first_block, uint16_t ext[6])
{
    size_t node;
    for (node = 0; node < len / BLK; node++) {
        const uint8_t *n = xt + node * BLK;
        unsigned nrecs, r, k;
        if (n[8] != 0xFF) /* leaf nodes only */
            continue;
        nrecs = ch_rd16(n + 10);
        if (nrecs > (BLK - 14) / 2)
            return "the extents B-tree is damaged";
        for (r = 0; r < nrecs; r++) {
            unsigned ro = ch_rd16(n + BLK - 2 * (r + 1));
            const uint8_t *rec;
            /* key: length 7, fork type, file ID, first block (8 bytes); then three extents */
            if (ro < 14 || ro + 20 > BLK)
                continue;
            rec = n + ro;
            if (rec[0] != 7 || rec[1] != fork_type || ch_rd32(rec + 2) != cnid ||
                ch_rd16(rec + 6) != first_block)
                continue;
            for (k = 0; k < 6; k++)
                ext[k] = ch_rd16(rec + 8 + 2 * k);
            return NULL;
        }
    }
    return "an extents record is missing from the extents B-tree";
}
