/*
 * pcfs_image.h: writes real FAT12, FAT16, FAT32 and ISO 9660 / Joliet file systems into memory from a list of
 * files and folders, and damages them on purpose. Used by mkpcdisk (files for live tests) and by the host
 * tests of the PC disk core. Plain C99; needs only memset, memcpy and strlen, so it also builds freestanding.
 * The output depends on the input alone.
 */
#ifndef COPLAND_PCFS_IMAGE_H
#define COPLAND_PCFS_IMAGE_H

#include <stddef.h>
#include <stdint.h>
#ifdef PFS_BARE /* freestanding: the program that includes this has them */
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
#else
#include <string.h>
#endif

#ifndef PFS_MAX_ITEMS
#define PFS_MAX_ITEMS 400
#endif
enum { PFS_UNITS16 = 256 };
enum { PFS_F_DIR = 1, PFS_F_HIDDEN = 2 };

typedef struct {
    int parent;          /* index of the folder, -1 for the root */
    const char *name;    /* UTF-8 */
    uint32_t size;
    uint32_t seed;       /* contents when data is NULL */
    const uint8_t *data;
    uint32_t flags;
} pfs_item;

/* What the writer did, for tests and for damage. */
typedef struct {
    uint32_t bytes; /* size of the image */
    /* FAT */
    uint32_t fat_type, spc, fat_offset, fat_bytes, root_offset, data_offset, clusters;
    uint32_t first_cluster[PFS_MAX_ITEMS];
    uint32_t entry_offset[PFS_MAX_ITEMS]; /* of the 8.3 entry; ISO: of the Joliet (else primary) record */
    /* ISO */
    uint32_t extent[PFS_MAX_ITEMS];
    uint32_t root_record;                 /* offset of the root directory's first block */
} pfs_layout;

static inline uint8_t pfs_byte(uint32_t seed, uint32_t i)
{
    return (uint8_t)(seed * 37u + i + (i >> 9) * 11u + (i >> 17));
}

static inline uint8_t pfs_content(const pfs_item *it, uint32_t i)
{
    return it->data != NULL ? it->data[i] : pfs_byte(it->seed, i);
}

static inline void pfs_le16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static inline void pfs_le32(uint8_t *p, uint32_t v)
{
    pfs_le16(p, v);
    pfs_le16(p + 2, v >> 16);
}

static inline void pfs_be16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void pfs_be32(uint8_t *p, uint32_t v)
{
    pfs_be16(p, v >> 16);
    pfs_be16(p + 2, v);
}

static inline uint32_t pfs_utf16(const char *s, uint16_t *out)
{
    const uint8_t *p = (const uint8_t *)s;
    uint32_t n = 0;

    while (*p != 0 && n + 2u < PFS_UNITS16) {
        uint32_t c = *p++, more = 0;
        if (c >= 0xF0) {
            c &= 7;
            more = 3;
        } else if (c >= 0xE0) {
            c &= 15;
            more = 2;
        } else if (c >= 0xC0) {
            c &= 31;
            more = 1;
        }
        while (more-- > 0u)
            c = (c << 6) | (uint32_t)(*p++ & 63);
        if (c >= 0x10000u) {
            c -= 0x10000u;
            out[n++] = (uint16_t)(0xD800u + (c >> 10));
            out[n++] = (uint16_t)(0xDC00u + (c & 1023u));
        } else {
            out[n++] = (uint16_t)c;
        }
    }
    return n;
}

/* ---- FAT -------------------------------------------------------------------------------------------- */

typedef struct {
    uint32_t type;     /* 12, 16 or 32 */
    uint32_t spc;      /* sectors per cluster */
    uint32_t sectors;  /* of the volume */
    uint32_t stride;   /* 1: files in one piece; n: every n-th cluster, so that chains are broken up */
    const char *label; /* up to 11 characters, or NULL */
    uint32_t few;      /* FAT32 with fewer than 65525 clusters (tools other than Microsoft's make these) */
} pfs_fat_opt;

typedef struct {
    uint8_t *img;
    pfs_layout *l;
    uint32_t next, stride, pass, clus_bytes;
    uint32_t type;
} pfs_fat;

static inline void pfs_fat_set(pfs_fat *f, uint32_t c, uint32_t v)
{
    uint32_t copy;

    for (copy = 0; copy < 2u; copy++) {
        uint8_t *t = f->img + f->l->fat_offset + copy * f->l->fat_bytes;
        if (f->type == 12) {
            uint32_t o = c + c / 2u;
            if (c & 1u) {
                t[o] = (uint8_t)((t[o] & 0x0F) | ((v << 4) & 0xF0));
                t[o + 1] = (uint8_t)(v >> 4);
            } else {
                t[o] = (uint8_t)v;
                t[o + 1] = (uint8_t)((t[o + 1] & 0xF0) | ((v >> 8) & 0x0F));
            }
        } else if (f->type == 16) {
            pfs_le16(t + 2u * c, v);
        } else {
            pfs_le32(t + 4u * c, v & 0x0FFFFFFFu);
        }
    }
}

static inline uint32_t pfs_take(pfs_fat *f)
{
    uint32_t c = f->next;

    f->next += f->stride;
    if (f->next >= f->l->clusters + 2u)
        f->next = 2u + ++f->pass;
    return c;
}

static inline uint32_t pfs_le_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* The next cluster of an intact chain. */
static inline uint32_t pfs_fat_get(const pfs_fat *f, uint32_t c)
{
    const uint8_t *t = f->img + f->l->fat_offset;

    if (f->type == 12) {
        uint32_t o = c + c / 2u, v = (uint32_t)t[o] | ((uint32_t)t[o + 1] << 8);
        return (c & 1u) ? v >> 4 : v & 0xFFFu;
    }
    if (f->type == 16)
        return (uint32_t)t[2u * c] | ((uint32_t)t[2u * c + 1] << 8);
    return pfs_le_get32(t + 4u * c);
}

/* A chain of n clusters; returns the first, the list goes to out. */
static inline void pfs_chain(pfs_fat *f, uint32_t n, uint32_t *out)
{
    uint32_t i;

    for (i = 0; i < n; i++)
        out[i] = pfs_take(f);
    for (i = 0; i < n; i++)
        pfs_fat_set(f, out[i], i + 1u < n ? out[i + 1u] : 0x0FFFFFFFu);
}

static inline uint8_t *pfs_cluster(pfs_fat *f, uint32_t c)
{
    return f->img + f->l->data_offset + (size_t)(c - 2u) * f->clus_bytes;
}

static inline int pfs_short_char(uint16_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

/* 1 if the name can be stored as an 8.3 name with the NT case bits alone. */
static inline int pfs_is_short(const uint16_t *s, uint32_t n, uint8_t *name11, uint8_t *nt)
{
    uint32_t i, dot = n, part;

    for (i = 0; i < n; i++)
        if (s[i] == '.') {
            if (dot != n)
                return 0;
            dot = i;
        }
    if (dot == 0 || dot > 8 || (dot < n && (n - dot - 1u == 0 || n - dot - 1u > 3)))
        return 0;
    memset(name11, ' ', 11);
    *nt = 0;
    for (part = 0; part < 2; part++) {
        uint32_t from = part ? dot + 1u : 0, to = part ? n : dot, lower = 0, upper = 0;
        for (i = from; i < to; i++) {
            uint16_t c = s[i];
            if (c >= 'a' && c <= 'z') {
                lower = 1;
                c = (uint16_t)(c - 32);
            } else if (c >= 'A' && c <= 'Z') {
                upper = 1;
            }
            if (!pfs_short_char(c))
                return 0;
            name11[(part ? 8u : 0u) + i - from] = (uint8_t)c;
        }
        if (lower && upper)
            return 0;
        if (lower)
            *nt |= part ? 0x10 : 0x08;
    }
    return 1;
}

static inline uint8_t pfs_sum(const uint8_t *n)
{
    uint32_t i, s = 0;

    for (i = 0; i < 11; i++)
        s = (((s & 1u) << 7) + (s >> 1) + n[i]) & 0xFFu;
    return (uint8_t)s;
}

/* The entries of one item: writes them at e (if e is not NULL) and returns their number. */
static inline uint32_t pfs_entries(const pfs_item *it, uint32_t number, uint8_t *e, uint32_t first, uint32_t size)
{
    static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    uint16_t u[PFS_UNITS16];
    uint8_t name[11], nt = 0;
    uint32_t n = pfs_utf16(it->name, u), longs = 0, i, k;

    if (!pfs_is_short(u, n, name, &nt)) {
        uint32_t v = number, digits = 1, base = 0;
        longs = (n + 12u) / 13u;
        nt = 0;
        memset(name, ' ', 11);
        while (v >= 10u) {
            v /= 10u;
            digits++;
        }
        for (i = 0; i < n && base < 7u - digits; i++) {
            uint16_t c = u[i];
            if (c >= 'a' && c <= 'z')
                c = (uint16_t)(c - 32);
            if (pfs_short_char(c))
                name[base++] = (uint8_t)c;
        }
        name[base] = '~';
        for (v = number, i = digits; i > 0; i--, v /= 10u)
            name[base + i] = (uint8_t)('0' + v % 10u);
    }
    if (e == NULL)
        return longs + 1u;
    for (k = longs; k > 0; k--) {
        uint8_t *d = e + 32u * (longs - k);
        memset(d, 0, 32);
        d[0] = (uint8_t)(k | (k == longs ? 0x40u : 0u));
        d[11] = 0x0F;
        d[13] = pfs_sum(name);
        for (i = 0; i < 13; i++) {
            uint32_t x = (k - 1u) * 13u + i;
            pfs_le16(d + at[i], x < n ? u[x] : x == n ? 0u : 0xFFFFu);
        }
    }
    e += 32u * longs;
    memset(e, 0, 32);
    memcpy(e, name, 11);
    e[11] = (uint8_t)(((it->flags & PFS_F_DIR) ? 0x10 : 0x20) | ((it->flags & PFS_F_HIDDEN) ? 0x02 : 0));
    e[12] = nt;
    pfs_le16(e + 14, 0x6000);                             /* created 12:00:00 */
    pfs_le16(e + 16, (uint32_t)(((1996 - 1980) << 9) | (5 << 5) | 17));
    pfs_le16(e + 22, 0x73C0);                             /* written 14:30:00 */
    pfs_le16(e + 24, (uint32_t)(((1997 - 1980) << 9) | (8 << 5) | 4));
    pfs_le16(e + 20, first >> 16);
    pfs_le16(e + 26, first);
    pfs_le32(e + 28, size);
    return longs + 1u;
}

/* Returns the image's size in bytes, or 0 when the items do not fit. img has room for o->sectors * 512. */
static inline uint32_t pfs_build_fat(uint8_t *img, const pfs_fat_opt *o, const pfs_item *items, uint32_t n,
                                     pfs_layout *l)
{
    static uint32_t chain[4096]; /* one file or folder */
    pfs_fat f;
    uint32_t reserved = o->type == 32 ? 32u : 1u, root_entries = o->type == 32 ? 0u : 512u;
    uint32_t root_secs = root_entries * 32u / 512u, fatsz = 1, clusters = 0, i, d, pass;
    uint8_t *b = img;

    memset(img, 0, (size_t)o->sectors * 512u);
    memset(l, 0, sizeof *l);
    for (pass = 0; pass < 8; pass++) {
        uint32_t need;
        clusters = (o->sectors - reserved - 2u * fatsz - root_secs) / o->spc;
        need = o->type == 12 ? ((clusters + 2u) * 3u + 1u) / 2u : (clusters + 2u) * (o->type / 8u);
        fatsz = (need + 511u) / 512u;
    }
    clusters = (o->sectors - reserved - 2u * fatsz - root_secs) / o->spc;
    if ((o->type == 12 && clusters >= 4085) || (o->type == 16 && (clusters < 4085 || clusters >= 65525)) ||
        (o->type == 32 && clusters < 65525 && !o->few))
        return 0;
    l->fat_type = o->type;
    l->spc = o->spc;
    l->clusters = clusters;
    l->fat_offset = reserved * 512u;
    l->fat_bytes = fatsz * 512u;
    l->root_offset = (reserved + 2u * fatsz) * 512u;
    l->data_offset = l->root_offset + root_secs * 512u;
    l->bytes = o->sectors * 512u;
    f.img = img;
    f.l = l;
    f.type = o->type;
    f.stride = o->stride ? o->stride : 1u;
    f.pass = 0;
    f.next = 2;
    f.clus_bytes = o->spc * 512u;

    b[0] = 0xEB;
    b[1] = 0x3C;
    b[2] = 0x90;
    memcpy(b + 3, "MSDOS5.0", 8);
    pfs_le16(b + 11, 512);
    b[13] = (uint8_t)o->spc;
    pfs_le16(b + 14, reserved);
    b[16] = 2;
    pfs_le16(b + 17, root_entries);
    if (o->sectors < 65536u && o->type != 32)
        pfs_le16(b + 19, o->sectors);
    else
        pfs_le32(b + 32, o->sectors);
    b[21] = 0xF8;
    if (o->type == 32) {
        pfs_le32(b + 36, fatsz);
        pfs_le32(b + 44, 2);
        b[66] = 0x29;
    } else {
        pfs_le16(b + 22, fatsz);
        b[38] = 0x29;
    }
    memset(b + (o->type == 32 ? 71 : 43), ' ', 11);
    if (o->label != NULL)
        memcpy(b + (o->type == 32 ? 71 : 43), o->label, strlen(o->label));
    b[510] = 0x55;
    b[511] = 0xAA;
    pfs_fat_set(&f, 0, 0x0FFFFFF8u);
    pfs_fat_set(&f, 1, 0x0FFFFFFFu);

    /* folders first, the root (-1) before them, so that their clusters are known; then the files */
    for (d = 0; d <= n; d++) {
        int dir = (int)d - 1;
        uint32_t entries = dir < 0 ? (o->label != NULL ? 1u : 0u) : 2u, count;
        if (dir >= 0 && !(items[dir].flags & PFS_F_DIR))
            continue;
        for (i = 0; i < n; i++)
            if (items[i].parent == dir)
                entries += pfs_entries(&items[i], i + 1u, NULL, 0, 0);
        if (dir < 0 && o->type != 32) {
            if (entries > root_entries)
                return 0;
            continue;
        }
        count = (entries * 32u + f.clus_bytes) / f.clus_bytes; /* one spare entry ends the folder */
        if (count > 4096u)
            return 0;
        pfs_chain(&f, count, chain);
        if (dir < 0)
            pfs_le32(b + 44, chain[0]);
        else
            l->first_cluster[dir] = chain[0];
    }
    for (i = 0; i < n; i++) {
        uint32_t count, k, j;
        if ((items[i].flags & PFS_F_DIR) || items[i].size == 0)
            continue;
        count = (items[i].size + f.clus_bytes - 1u) / f.clus_bytes;
        if (count > 4096u || f.next + (uint64_t)count * f.stride > 4u * (uint64_t)clusters)
            return 0;
        pfs_chain(&f, count, chain);
        l->first_cluster[i] = chain[0];
        for (k = 0; k < count; k++) {
            uint8_t *c = pfs_cluster(&f, chain[k]);
            for (j = 0; j < f.clus_bytes && k * f.clus_bytes + j < items[i].size; j++)
                c[j] = pfs_content(&items[i], k * f.clus_bytes + j);
        }
    }
    /* the folders' entries */
    for (d = 0; d <= n; d++) {
        int dir = (int)d - 1;
        uint32_t c, at = 0;
        uint8_t ent[32 * 21];
        if (dir >= 0 && !(items[dir].flags & PFS_F_DIR))
            continue;
        c = dir >= 0 ? l->first_cluster[dir] : o->type == 32 ? pfs_le_get32(b + 44) : 0;
#define PFS_EMIT(src, from)                                                                                 \
    do {                                                                                                    \
        uint32_t off_;                                                                                      \
        if (c == 0) {                                                                                       \
            off_ = l->root_offset + at;                                                                     \
        } else {                                                                                            \
            if (at == f.clus_bytes) {                                                                       \
                c = pfs_fat_get(&f, c);                                                                     \
                at = 0;                                                                                     \
            }                                                                                               \
            off_ = (uint32_t)(pfs_cluster(&f, c) - img) + at;                                               \
        }                                                                                                   \
        memcpy(img + off_, (src) + (from), 32);                                                             \
        last = off_;                                                                                        \
        at += 32;                                                                                           \
    } while (0)
        {
            uint32_t last = 0;
            if (dir < 0 && o->label != NULL) {
                memset(ent, 0, 32);
                memset(ent, ' ', 11);
                memcpy(ent, o->label, strlen(o->label));
                ent[11] = 0x08;
                PFS_EMIT(ent, 0);
            }
            if (dir >= 0) {
                pfs_item dot = { 0, "DOT", 0, 0, NULL, PFS_F_DIR };
                pfs_entries(&dot, 0, ent, c, 0);
                memcpy(ent, ".          ", 11);
                PFS_EMIT(ent, 0);
                pfs_entries(&dot, 0, ent, items[dir].parent < 0 ? 0 : l->first_cluster[items[dir].parent], 0);
                memcpy(ent, "..         ", 11);
                PFS_EMIT(ent, 0);
            }
            for (i = 0; i < n; i++) {
                uint32_t count, k;
                if (items[i].parent != dir)
                    continue;
                count = pfs_entries(&items[i], i + 1u, ent, l->first_cluster[i],
                                    (items[i].flags & PFS_F_DIR) ? 0 : items[i].size);
                for (k = 0; k < count; k++)
                    PFS_EMIT(ent, 32u * k);
                l->entry_offset[i] = last;
            }
        }
    }
#undef PFS_EMIT
    return l->bytes;
}

/* ---- ISO 9660 / Joliet ------------------------------------------------------------------------------ */

typedef struct {
    int joliet;
    uint32_t max_extent; /* 0, or the bytes of one extent (a multiple of 2048): larger files get several */
    const char *label;   /* up to 16 characters */
} pfs_iso_opt;

static inline void pfs_both32(uint8_t *p, uint32_t v)
{
    pfs_le32(p, v);
    pfs_be32(p + 4, v);
}

static inline uint32_t pfs_iso_name(const pfs_item *it, int joliet, uint8_t *out)
{
    uint16_t u[PFS_UNITS16];
    uint32_t n = pfs_utf16(it->name, u), i, len = 0;

    if (joliet) {
        for (i = 0; i < n && len < 206; i++) {
            pfs_be16(out + len, u[i]);
            len += 2;
        }
        if (!(it->flags & PFS_F_DIR)) {
            pfs_be16(out + len, ';');
            pfs_be16(out + len + 2, '1');
            len += 4;
        }
    } else {
        for (i = 0; i < n && len < 30; i++) {
            uint16_t c = u[i];
            if (c >= 'a' && c <= 'z')
                c = (uint16_t)(c - 32);
            out[len++] = (uint8_t)((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_'
                                       ? c : '_');
        }
        if (!(it->flags & PFS_F_DIR)) {
            out[len++] = ';';
            out[len++] = '1';
        }
    }
    return len;
}

/* One directory record at dir + *at (dir NULL: only count). Records do not cross blocks. */
static inline uint32_t pfs_record(uint8_t *dir, uint32_t *at, const uint8_t *name, uint32_t nlen, uint32_t lba,
                                  uint32_t size, uint32_t flags)
{
    uint32_t len = 33u + nlen, where;
    uint8_t *r;

    len += len & 1u;
    if (*at / 2048u != (*at + len - 1u) / 2048u)
        *at = (*at / 2048u + 1u) * 2048u;
    where = *at;
    *at += len;
    if (dir == NULL)
        return where;
    r = dir + where;
    r[0] = (uint8_t)len;
    pfs_both32(r + 2, lba);
    pfs_both32(r + 10, size);
    r[18] = 97; /* 1997-08-04 14:30:00, GMT+2 */
    r[19] = 8;
    r[20] = 4;
    r[21] = 14;
    r[22] = 30;
    r[24] = 8;
    r[25] = (uint8_t)flags;
    pfs_le16(r + 28, 1);
    pfs_be16(r + 30, 1);
    r[32] = (uint8_t)nlen;
    memcpy(r + 33, name, nlen);
    return where;
}

/* The directory of folder `dir` (-1: root) of one tree. Returns its bytes; writes it when at_img != NULL. */
static inline uint32_t pfs_iso_dir(uint8_t *out, const pfs_item *items, uint32_t n, int dir, int joliet,
                                   const pfs_iso_opt *o, pfs_layout *l, const uint32_t *dir_lba,
                                   const uint32_t *dir_len, uint32_t base_offset)
{
    uint32_t at = 0, i;
    uint8_t name[220];
    int self = dir + 1, up = dir < 0 ? 0 : items[dir].parent + 1;

    name[0] = 0;
    pfs_record(out, &at, name, 1, out ? dir_lba[self] : 0, out ? dir_len[self] : 0, 2);
    name[0] = 1;
    pfs_record(out, &at, name, 1, out ? dir_lba[up] : 0, out ? dir_len[up] : 0, 2);
    for (i = 0; i < n; i++) {
        uint32_t nlen, lba, size, off = 0, flags;
        if (items[i].parent != dir)
            continue;
        nlen = pfs_iso_name(&items[i], joliet, name);
        flags = (items[i].flags & PFS_F_HIDDEN) ? 1u : 0u;
        if (items[i].flags & PFS_F_DIR) {
            uint32_t where = pfs_record(out, &at, name, nlen, out ? dir_lba[i + 1] : 0, out ? dir_len[i + 1] : 0,
                                        flags | 2u);
            if (out)
                l->entry_offset[i] = base_offset + where;
            continue;
        }
        lba = l->extent[i];
        size = items[i].size;
        do {
            uint32_t part = size - off, where;
            if (o->max_extent != 0 && part > o->max_extent)
                part = o->max_extent;
            where = pfs_record(out, &at, name, nlen, size ? lba + off / 2048u : 0, part,
                               flags | (off + part < size ? 0x80u : 0u));
            if (out && off == 0)
                l->entry_offset[i] = base_offset + where;
            off += part;
        } while (off < size);
    }
    return (at + 2047u) / 2048u * 2048u;
}

/* Returns the image's size, or 0 when it does not fit cap bytes. */
static inline uint32_t pfs_build_iso(uint8_t *img, uint32_t cap, const pfs_iso_opt *o, const pfs_item *items,
                                     uint32_t n, pfs_layout *l)
{
    static uint32_t lba[2][PFS_MAX_ITEMS + 1], len[2][PFS_MAX_ITEMS + 1];
    uint32_t next = 19, i, d, tree, trees = o->joliet ? 2u : 1u, j;

    if (n > PFS_MAX_ITEMS)
        return 0;
    memset(l, 0, sizeof *l);
    for (tree = 0; tree < trees; tree++)
        for (d = 0; d <= n; d++) {
            int dir = (int)d - 1;
            if (dir >= 0 && !(items[dir].flags & PFS_F_DIR))
                continue;
            len[tree][d] = pfs_iso_dir(NULL, items, n, dir, (int)tree, o, l, NULL, NULL, 0);
            lba[tree][d] = next;
            next += len[tree][d] / 2048u;
        }
    for (i = 0; i < n; i++)
        if (!(items[i].flags & PFS_F_DIR) && items[i].size != 0) {
            l->extent[i] = next;
            next += (items[i].size + 2047u) / 2048u;
        }
    if ((uint64_t)next * 2048u > cap)
        return 0;
    memset(img, 0, (size_t)next * 2048u);
    for (tree = 0; tree <= trees; tree++) { /* the descriptors, then the terminator */
        uint8_t *v = img + (16u + tree) * 2048u;
        uint32_t at = 0, k;
        uint8_t zero = 0;
        v[0] = tree == trees ? 255 : tree == 0 ? 1 : 2;
        memcpy(v + 1, "CD001", 5);
        v[6] = 1;
        if (tree == trees)
            break;
        if (tree == 1)
            memcpy(v + 88, "%/E", 3);
        for (k = 0; k < (tree ? 16u : 32u); k++) {
            uint8_t c = o->label != NULL && k < strlen(o->label) ? (uint8_t)o->label[k] : ' ';
            if (tree)
                pfs_be16(v + 40 + 2u * k, c);
            else
                v[40 + k] = c;
        }
        pfs_both32(v + 80, next);
        pfs_le16(v + 128, 2048);
        pfs_be16(v + 130, 2048);
        pfs_record(v + 156, &at, &zero, 1, lba[tree][0], len[tree][0], 2);
        memcpy(v + 813, "1997080414300000", 16);
        v[829] = 8;
        v[881] = 1;
    }
    for (tree = 0; tree < trees; tree++)
        for (d = 0; d <= n; d++) {
            int dir = (int)d - 1;
            if (dir >= 0 && !(items[dir].flags & PFS_F_DIR))
                continue;
            pfs_iso_dir(img + lba[tree][d] * 2048u, items, n, dir, (int)tree, o, l, lba[tree], len[tree],
                        lba[tree][d] * 2048u);
        }
    for (i = 0; i < n; i++)
        if (!(items[i].flags & PFS_F_DIR))
            for (j = 0; j < items[i].size; j++)
                img[(size_t)l->extent[i] * 2048u + j] = pfs_content(&items[i], j);
    for (i = 0; i < n; i++)
        if (items[i].flags & PFS_F_DIR)
            l->extent[i] = lba[trees - 1u][i + 1];
    l->root_record = lba[trees - 1u][0] * 2048u;
    l->bytes = next * 2048u;
    return l->bytes;
}

#endif /* COPLAND_PCFS_IMAGE_H */
