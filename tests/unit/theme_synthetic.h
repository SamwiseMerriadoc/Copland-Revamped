/* A small sound theme made by hand, and its resource fork, for the tests of theme_check.h and of the host
 * tool. The includer has theme_recolor.h (TR_TYPE), <stdint.h>, <stdlib.h>, <string.h> and T(a, b, c, d). */
#ifndef COPLAND_TEST_THEME_SYNTHETIC_H
#define COPLAND_TEST_THEME_SYNTHETIC_H

static void be16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void be32(uint8_t *p, uint32_t v)
{
    be16(p, v >> 16);
    be16(p + 2, v);
}

/* ---- a synthetic theme ---- */
typedef struct {
    uint32_t type;
    int id, attributes;
    uint8_t data[256];
    uint32_t len;
} Res;

enum { kTdat, kIdoi, kPlut, kClr, kClut, kPpat, kPxm, kLayo, kCltn, kTxto, kFrme, kResources };

static uint32_t put_table(uint8_t *p, int n)
{
    memset(p, 0, 8u + 8u * (size_t)n);
    be16(p + 6, (uint32_t)(n - 1));
    for (int i = 0; i < n; i++)
        be16(p + 8 + 8 * i, (uint32_t)i);
    for (int i = 0; i < n; i++) /* gray, so that a recoloring changes something */
        for (int k = 1; k < 4; k++)
            be16(p + 8 + 8 * i + 2 * k, 0x8888);
    return 8u + 8u * (uint32_t)n;
}

static void make_resources(Res *r)
{
    static const uint32_t types[kResources] = {T('t', 'd', 'a', 't'), T('i', 'd', 'o', 'i'), T('p', 'l', 'u', 't'),
                                               T('c', 'l', 'r', '#'), T('c', 'l', 'u', 't'), T('p', 'p', 'a', 't'),
                                               T('p', 'x', 'm', '#'), T('l', 'a', 'y', 'o'), T('c', 'l', 't', 'n'),
                                               T('t', 'x', 't', 'o'), T('f', 'r', 'm', 'e')};
    static const int ids[kResources] = {1, 0, 386, 384, 7000, 7001, 128, 128, 0, 1024, 384};
    memset(r, 0, sizeof *r * kResources);
    for (int i = 0; i < kResources; i++) {
        r[i].type = types[i];
        r[i].id = ids[i];
    }
    /* 'tdat': the clut and the pattern */
    uint8_t *p = r[kTdat].data;
    be32(p, types[kClut]), be16(p + 4, 7000), be16(p + 6, 7000);
    be32(p + 16, types[kPpat]), be16(p + 20, 7001), be16(p + 22, 7001);
    r[kTdat].len = 32;
    r[kIdoi].len = 80;
    p = r[kPlut].data;
    be32(p + 4, 2);
    be32(p + 8, types[kClut]), be16(p + 12, 7000), be16(p + 14, 3);
    be32(p + 16, types[kPpat]), be16(p + 20, 7001);
    r[kPlut].len = 24;
    p = r[kClr].data;
    be16(p + 2, 2);
    be16(p + 4, 7000), be16(p + 6, 1);
    be16(p + 8, 7000), be16(p + 10, 3);
    r[kClr].len = 12;
    r[kClut].len = put_table(r[kClut].data, 4);
    /* PixPat: header 28, PixMap 50 at 28, 8 x 4 pixels of 2 bytes a row at 78, the table at 86 */
    p = r[kPpat].data;
    be16(p, 1);
    be32(p + 2, 28);
    be32(p + 6, 78);
    be16(p + 28 + 4, 0x8002);
    be16(p + 28 + 10, 4);
    be16(p + 28 + 12, 8);
    be16(p + 28 + 32, 2);
    be32(p + 28 + 42, 86);
    r[kPpat].len = 86 + put_table(p + 86, 4);
    /* 'pxm#': two 8 x 3 pictures of depth 4, a mask each */
    p = r[kPxm].data;
    be16(p + 8, 3), be16(p + 10, 8);
    be16(p + 12, 4);
    be16(p + 20, 7000);
    be16(p + 22, 2);
    r[kPxm].len = 24 + 2 * 3 * (2 + 2) + 4 * 3 * 2;
    /* 'layo': one point, two elements */
    p = r[kLayo].data;
    be32(p + 4, 1);
    be16(p + 24, 2);
    be32(p + 26 + 24, types[kPxm]), be16(p + 26 + 28, 128);
    be32(p + 26 + 40 + 24, T('N', 'U', 'L', 'L'));
    r[kLayo].len = 26 + 2 * 40;
    /* 'cltn': an item of 6 bytes and one of 3 with its pad byte */
    p = r[kCltn].data;
    be32(p, 2);
    be32(p + 4, T('h', 'c', 'o', '*')), be16(p + 16, 6);
    be32(p + 24, T('a', 'c', 't', '*')), be16(p + 36, 3);
    r[kCltn].len = 42;
    p = r[kTxto].data;
    be32(p, 16);
    be16(p + 10, 3);
    r[kTxto].len = 16;
    r[kFrme].len = 28;
}

/* The fork in a buffer of exactly its length, so that a sanitizer sees any step outside. */
static uint8_t *build(const Res *r, int n, uint32_t *len)
{
    static uint8_t data[8192], map[4096];
    uint32_t data_len = 0, at[32];
    for (int i = 0; i < n; i++) {
        at[i] = data_len;
        be32(data + data_len, r[i].len);
        memcpy(data + data_len + 4, r[i].data, r[i].len);
        data_len += 4 + r[i].len;
    }
    memset(map, 0, sizeof map);
    uint32_t types = 28, refs = types + 2u + 8u * (uint32_t)n;
    be16(map + 24, types);
    be16(map + types, (uint32_t)(n - 1));
    for (int i = 0; i < n; i++) { /* a type entry per resource */
        be32(map + types + 2 + 8 * i, r[i].type);
        be16(map + types + 2 + 8 * i + 6, refs - types);
        be16(map + refs, (uint32_t)r[i].id);
        be16(map + refs + 2, 0xFFFF);
        be32(map + refs + 4, at[i]);
        map[refs + 4] = (uint8_t)r[i].attributes;
        refs += 12;
    }
    be16(map + 26, refs); /* the name list: one name */
    memcpy(map + refs, "\4name", 5);
    refs += 5;
    *len = 256 + data_len + refs;
    uint8_t *fork = malloc(*len);
    memset(fork, 0, 256);
    be32(fork, 256);
    be32(fork + 4, 256 + data_len);
    be32(fork + 8, data_len);
    be32(fork + 12, refs);
    memcpy(fork + 256, data, data_len);
    memcpy(fork + 256 + data_len, map, refs);
    return fork;
}

#endif /* COPLAND_TEST_THEME_SYNTHETIC_H */
