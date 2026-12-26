/*
 * ramdisk_format.h: writes an empty HFS volume (no partition map) into zeroed memory. Plain C99, no Toolbox
 * types: the plug-in BSRAMDisk and the host test compile the same text.
 *
 * Layout: sectors 0-1 boot blocks (zero), 2 the Master Directory Block, 3.. the volume bitmap, then the
 * allocation blocks (extents B-tree, catalog B-tree, free), the alternate Master Directory Block in the second
 * last sector. Allocation block: 512 bytes up to 8 MB, 1024 above (the number stays below 65,536).
 */
#ifndef COPLAND_RAMDISK_FORMAT_H
#define COPLAND_RAMDISK_FORMAT_H

#include <stdint.h>

enum { RDF_SECTOR = 512, RDF_MIN_SECTORS = 2048, RDF_MAX_SECTORS = 131072 };

/* Writes one 512-byte sector (the volume is zero before; only sectors that differ from zero are written).
 * 0 = done. */
typedef int (*RdfPut)(void *ctx, uint32_t sector, const uint8_t *data);

static inline void rdf_be16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void rdf_be32(uint8_t *p, uint32_t v)
{
    rdf_be16(p, v >> 16);
    rdf_be16(p + 2, v & 0xFFFFu);
}

static inline void rdf_zero(uint8_t *p, uint32_t n)
{
    volatile uint8_t *v = p; /* keeps the compiler from calling memset */
    uint32_t i;
    for (i = 0; i < n; i++)
        v[i] = 0;
}

typedef struct {
    uint32_t sectors;    /* of the volume */
    uint32_t spab;       /* sectors per allocation block */
    uint32_t bitmapSecs; /* sectors of the bitmap */
    uint32_t alStart;    /* first sector of allocation block 0 */
    uint32_t nAl;        /* allocation blocks */
    uint32_t treeSecs;   /* sectors of each B-tree */
    uint32_t treeAl;     /* allocation blocks of each B-tree */
} RdfGeometry;

/* 1 if a volume of this many sectors can be made. */
static inline int rdf_geometry(uint32_t sectors, RdfGeometry *g)
{
    uint32_t treeSecs, i;

    if (sectors < RDF_MIN_SECTORS || sectors > RDF_MAX_SECTORS)
        return 0;
    g->sectors = sectors;
    g->spab = sectors <= 16384u ? 1u : 2u;
    g->bitmapSecs = (sectors / g->spab + 4095u) / 4096u;
    for (i = 0; i < 2; i++) { /* the bitmap's own size changes the number of blocks: twice is enough */
        g->alStart = 3u + g->bitmapSecs;
        g->nAl = (sectors - g->alStart - 2u) / g->spab;
        g->bitmapSecs = (g->nAl + 4095u) / 4096u;
    }
    g->alStart = 3u + g->bitmapSecs;
    g->nAl = (sectors - g->alStart - 2u) / g->spab;
    treeSecs = sectors / 128u;
    if (treeSecs < 32u)
        treeSecs = 32u;
    if (treeSecs > 1024u)
        treeSecs = 1024u;
    g->treeAl = (treeSecs + g->spab - 1u) / g->spab;
    g->treeSecs = g->treeAl * g->spab;
    return g->nAl <= 65535u && 2u * g->treeAl < g->nAl;
}

/* The header node of a B-tree with `used` nodes in use (1 empty, 2 with one leaf) of `total` nodes. */
static inline void rdf_header_node(uint8_t *n, uint32_t total, uint32_t used, uint32_t leafRecords,
                                   uint32_t maxKey)
{
    rdf_zero(n, RDF_SECTOR);
    n[8] = 1;                                  /* kind: header node */
    rdf_be16(n + 10, 3);                       /* records */
    rdf_be16(n + 14, used > 1 ? 1u : 0u);      /* depth */
    rdf_be32(n + 16, used > 1 ? 1u : 0u);      /* root node */
    rdf_be32(n + 20, leafRecords);
    rdf_be32(n + 24, used > 1 ? 1u : 0u);      /* first leaf */
    rdf_be32(n + 28, used > 1 ? 1u : 0u);      /* last leaf */
    rdf_be16(n + 32, RDF_SECTOR);              /* node size */
    rdf_be16(n + 34, maxKey);
    rdf_be32(n + 36, total);
    rdf_be32(n + 40, total - used);
    n[248] = (uint8_t)(used > 1 ? 0xC0 : 0x80); /* map record: the nodes in use */
    rdf_be16(n + 510, 14);
    rdf_be16(n + 508, 120);
    rdf_be16(n + 506, 248);
    rdf_be16(n + 504, 504);
}

/* The leaf node with the root folder and its thread. */
static inline void rdf_root_leaf(uint8_t *n, const uint8_t *name, uint32_t nameLen, uint32_t date)
{
    uint8_t *p;
    uint32_t i, keyBytes;

    rdf_zero(n, RDF_SECTOR);
    n[8] = 0xFF; /* leaf */
    n[9] = 1;    /* height */
    rdf_be16(n + 10, 2);

    /* record 0: key (parent 1, volume name), folder record of directory 2 */
    p = n + 14;
    keyBytes = (7u + nameLen + 1u) & ~1u; /* length byte, reserved, parent, name, padded to even */
    p[0] = (uint8_t)(6u + nameLen);
    rdf_be32(p + 2, 1);
    p[6] = (uint8_t)nameLen;
    for (i = 0; i < nameLen; i++)
        p[7 + i] = name[i];
    p += keyBytes;
    p[0] = 1; /* directory */
    rdf_be32(p + 6, 2);
    rdf_be32(p + 10, date);
    rdf_be32(p + 14, date);
    p += 70;

    /* record 1: key (parent 2, ""), thread of directory 2 */
    rdf_be16(n + 508, (uint32_t)(p - n));
    p[0] = 6;
    rdf_be32(p + 2, 2);
    p += 8;
    p[0] = 3; /* directory thread */
    rdf_be32(p + 10, 1);
    p[14] = (uint8_t)nameLen;
    for (i = 0; i < nameLen; i++)
        p[15 + i] = name[i];
    p += 46;
    rdf_be16(n + 510, 14);
    rdf_be16(n + 506, (uint32_t)(p - n)); /* free space */
}

static inline void rdf_mdb(uint8_t *m, const RdfGeometry *g, const uint8_t *name, uint32_t nameLen, uint32_t date)
{
    uint32_t i, al = g->spab * RDF_SECTOR;

    rdf_zero(m, RDF_SECTOR);
    rdf_be16(m + 0, 0x4244); /* 'BD' */
    rdf_be32(m + 2, date);
    rdf_be32(m + 6, date);
    rdf_be16(m + 10, 0x0100); /* unmounted cleanly */
    rdf_be16(m + 14, 3);      /* bitmap */
    rdf_be16(m + 16, 2u * g->treeAl);
    rdf_be16(m + 18, g->nAl);
    rdf_be32(m + 20, al);
    rdf_be32(m + 24, 4u * al); /* clump */
    rdf_be16(m + 28, g->alStart);
    rdf_be32(m + 30, 16); /* next file ID */
    rdf_be16(m + 34, g->nAl - 2u * g->treeAl);
    m[36] = (uint8_t)nameLen;
    for (i = 0; i < nameLen; i++)
        m[37 + i] = name[i];
    rdf_be32(m + 74, g->treeSecs * RDF_SECTOR); /* extents clump */
    rdf_be32(m + 78, g->treeSecs * RDF_SECTOR); /* catalog clump */
    rdf_be32(m + 130, g->treeSecs * RDF_SECTOR); /* extents file: blocks 0.. */
    rdf_be16(m + 136, g->treeAl);            /* first extent: start 0, length */
    rdf_be32(m + 146, g->treeSecs * RDF_SECTOR); /* catalog file: behind it */
    rdf_be16(m + 150, g->treeAl);            /* first extent: start */
    rdf_be16(m + 152, g->treeAl);            /* first extent: length */
}

/* Writes the volume. buf: 512 bytes of work space. name: the volume name, 1..27 characters. 0 = done. */
static inline int rdf_format(RdfPut put, void *ctx, uint32_t sectors, const uint8_t *name, uint32_t nameLen,
                             uint32_t date, uint8_t *buf)
{
    RdfGeometry g;
    uint32_t i, used, s;

    if (nameLen < 1 || nameLen > 27 || !rdf_geometry(sectors, &g))
        return -1;
    used = 2u * g.treeAl;
    for (s = 0; s * 4096u < used; s++) { /* the bitmap sectors that have a bit set */
        rdf_zero(buf, RDF_SECTOR);
        for (i = 0; i < 4096u && s * 4096u + i < used; i++)
            buf[i >> 3] = (uint8_t)(buf[i >> 3] | (0x80u >> (i & 7u)));
        if (put(ctx, 3u + s, buf) != 0)
            return -1;
    }
    rdf_header_node(buf, g.treeSecs, 1, 0, 7);
    if (put(ctx, g.alStart, buf) != 0)
        return -1;
    rdf_header_node(buf, g.treeSecs, 2, 2, 37);
    if (put(ctx, g.alStart + g.treeSecs, buf) != 0)
        return -1;
    rdf_root_leaf(buf, name, nameLen, date);
    if (put(ctx, g.alStart + g.treeSecs + 1u, buf) != 0)
        return -1;
    rdf_mdb(buf, &g, name, nameLen, date);
    if (put(ctx, sectors - 2u, buf) != 0)
        return -1;
    return put(ctx, 2, buf); /* the volume header last: without it nothing is a volume */
}

#endif /* COPLAND_RAMDISK_FORMAT_H */
