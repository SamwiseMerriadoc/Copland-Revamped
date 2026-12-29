/*
 * test_mkicon_png.c — CTest for mkicon's PNG reader, its derived 16 x 16 icons and its --list mode (the
 * table of icons that goldenpatch installs). Asset-free (Rule 17): the PNGs are made here, from known bytes,
 * with stored and fixed-Huffman deflate blocks and all five row filters; the real pictures, which use
 * dynamic Huffman blocks, are in the repository (tools/host/goldenpatch/contributed_icons).
 *
 * usage: test_mkicon_png <mkicon binary> <scratch dir> <contributed_icons dir> <panel_icons_data.h>
 *
 * What it holds:
 *  - the decoder: RGB and RGBA, stored and fixed blocks, filters 0 to 4, several IDAT chunks, and its refusals
 *    (size, 16 bits, palette, interlace, CRC, truncation, Adler-32, oversized chunk, no IDAT, ...);
 *  - the derived 16 x 16 pictures on a small synthetic picture, expected bytes worked out by hand below;
 *  - --list refusals (field count, creator length, SHA-256, missing file) and a good list;
 *  - the real pictures: each file's SHA-256 against contributed_icons.list, the hash of each of the six
 *    resources and one row of icl8 (all computed outside this repository by a separate script from the same
 *    PNGs), the colours that are not in the system table and the entry each goes to;
 *  - panel_icons_data.h, which goldenpatch compiles, equals byte for byte what mkicon --list makes from the list
 *    and the pictures now, so it cannot go stale.
 */
#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"
#include "png_read.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static const char *g_case = "";
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static const char *g_tool, *g_dir, *g_icons, *g_header;

/* ------------------------------------------------------------------ a PNG writer, for the tests */

typedef struct {
    int ctype;       /* 2 or 6; others make a picture the reader must refuse */
    int depth;       /* 8 */
    int interlace;   /* 0 */
    unsigned w, h;   /* 32 */
    int deflate;     /* 0 stored blocks, 1 fixed Huffman */
    int filters;     /* 0: all rows filter 0; 1: rows cycle through filters 0 to 4 */
    int idat_parts;  /* the compressed data cut into this many IDAT chunks (1 or more) */
    int bad_crc;     /* the CRC of the first IDAT is wrong */
    int bad_adler;
    int bad_header;  /* the zlib header check bits are wrong */
    int drop_idat;
    int cut_at;      /* 0, or the file ends after this many bytes */
    int huge_chunk;  /* an extra chunk whose length is larger than the file */
    int unknown_critical;
    int ancillary;   /* a tEXt chunk before the data */
    int stored_bad_nlen;
    int ihdr_len;    /* 13 or other */
    int trailing;    /* bytes after IEND are ignored by the reader? no: they are not read */
} png_opts;

static uint32_t crc32_ref(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

static void put32(ch_buf *b, uint32_t v)
{
    ch_buf_u8(b, (uint8_t)(v >> 24));
    ch_buf_u8(b, (uint8_t)(v >> 16));
    ch_buf_u8(b, (uint8_t)(v >> 8));
    ch_buf_u8(b, (uint8_t)v);
}

static void chunk(ch_buf *f, const char *type, const uint8_t *data, size_t n, int bad_crc)
{
    ch_buf t;
    uint32_t crc;
    ch_buf_init(&t);
    ch_buf_put(&t, type, 4);
    ch_buf_put(&t, data, n);
    crc = crc32_ref(t.p, t.len);
    put32(f, (uint32_t)n);
    ch_buf_put(f, t.p, t.len);
    put32(f, bad_crc ? crc ^ 1u : crc);
    ch_buf_free(&t);
}

static int paeth_ref(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}

/* The filtered scanlines of pixels (bpp bytes each), one filter byte a row. */
static void filter_rows(const uint8_t *px, unsigned w, unsigned h, unsigned bpp, int cycle, ch_buf *out)
{
    unsigned y, x;
    for (y = 0; y < h; y++) {
        int f = cycle ? (int)(y % 5) : 0;
        ch_buf_u8(out, (uint8_t)f);
        for (x = 0; x < w * bpp; x++) {
            const uint8_t *row = px + (size_t)y * w * bpp, *up = y ? row - (size_t)w * bpp : NULL;
            int a = x >= bpp ? row[x - bpp] : 0, b = up ? up[x] : 0, c = (up && x >= bpp) ? up[x - bpp] : 0, p = 0;
            switch (f) {
            case 1: p = a; break;
            case 2: p = b; break;
            case 3: p = (a + b) / 2; break;
            case 4: p = paeth_ref(a, b, c); break;
            default: break;
            }
            ch_buf_u8(out, (uint8_t)(row[x] - p));
        }
    }
}

typedef struct {
    ch_buf *out;
    uint32_t acc;
    int n;
} bits;

static void put_bits(bits *b, uint32_t v, int count) /* least significant bit first */
{
    int i;
    for (i = 0; i < count; i++) {
        b->acc |= ((v >> i) & 1u) << b->n;
        if (++b->n == 8) {
            ch_buf_u8(b->out, (uint8_t)b->acc);
            b->acc = 0;
            b->n = 0;
        }
    }
}

static void put_code(bits *b, uint32_t code, int len) /* Huffman codes go most significant bit first */
{
    int i;
    for (i = len - 1; i >= 0; i--)
        put_bits(b, (code >> i) & 1u, 1);
}

static void fixed_symbol(bits *b, int s)
{
    if (s < 144)
        put_code(b, 0x30u + (uint32_t)s, 8);
    else if (s < 256)
        put_code(b, 0x190u + (uint32_t)(s - 144), 9);
    else if (s < 280)
        put_code(b, (uint32_t)(s - 256), 7);
    else
        put_code(b, 0xC0u + (uint32_t)(s - 280), 8);
}

/* The RFC 1951 length codes, typed here from the table of the RFC. */
static const struct {
    int base, extra;
} kLen[29] = {{3, 0},  {4, 0},  {5, 0},  {6, 0},   {7, 0},   {8, 0},   {9, 0},   {10, 0},  {11, 1}, {13, 1},
              {15, 1}, {17, 1}, {19, 2}, {23, 2},  {27, 2},  {31, 2},  {35, 3},  {43, 3},  {51, 3}, {59, 3},
              {67, 4}, {83, 4}, {99, 4}, {115, 4}, {131, 5}, {163, 5}, {195, 5}, {227, 5}, {258, 0}};

static void deflate_fixed(const uint8_t *raw, size_t n, ch_buf *out)
{
    bits b;
    size_t i = 0;
    b.out = out;
    b.acc = 0;
    b.n = 0;
    put_bits(&b, 1, 1); /* last block */
    put_bits(&b, 1, 2); /* fixed */
    while (i < n) {
        size_t run = 1;
        while (i + run < n && run < 258 && raw[i + run] == raw[i])
            run++;
        if (i > 0 && run >= 3 && raw[i - 1] == raw[i]) { /* distance 1: a run of the byte before */
            int k = 28;
            while (kLen[k].base > (int)run)
                k--;
            fixed_symbol(&b, 257 + k);
            put_bits(&b, (uint32_t)((int)run - kLen[k].base), kLen[k].extra);
            put_code(&b, 0, 5); /* distance code 0 = 1 */
            i += (size_t)kLen[k].base + (size_t)((int)run - kLen[k].base);
            continue;
        }
        fixed_symbol(&b, raw[i]);
        i++;
    }
    fixed_symbol(&b, 256);
    if (b.n)
        ch_buf_u8(out, (uint8_t)b.acc);
}

static void deflate_stored(const uint8_t *raw, size_t n, int bad_nlen, ch_buf *out)
{
    size_t at = 0;
    do {
        size_t k = n - at > 1000 ? 1000 : n - at; /* several blocks */
        int last = at + k == n;
        ch_buf_u8(out, (uint8_t)last);
        ch_buf_u8(out, (uint8_t)k);
        ch_buf_u8(out, (uint8_t)(k >> 8));
        ch_buf_u8(out, (uint8_t)(~k ^ (bad_nlen ? 1u : 0u)));
        ch_buf_u8(out, (uint8_t)((~k) >> 8));
        ch_buf_put(out, raw + at, k);
        at += k;
    } while (at < n);
}

static uint32_t adler_ref(const uint8_t *p, size_t n)
{
    uint32_t a = 1, b = 0;
    size_t i;
    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

/* The zlib stream of raw scanlines. */
static void zlib_stream(const uint8_t *raw, size_t n, const png_opts *o, ch_buf *z)
{
    uint32_t ad = adler_ref(raw, n);
    ch_buf_u8(z, 0x78);
    ch_buf_u8(z, o->bad_header ? 0x02 : 0x01); /* 0x7801 is a multiple of 31, 0x7802 is not */
    if (o->deflate)
        deflate_fixed(raw, n, z);
    else
        deflate_stored(raw, n, o->stored_bad_nlen, z);
    put32(z, o->bad_adler ? ad ^ 0x100u : ad);
}

static void make_png(const uint8_t *px, const png_opts *o, ch_buf *f)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    uint8_t ihdr[32];
    ch_buf raw, z;
    unsigned bpp = o->ctype == 6 ? 4u : 3u;
    size_t part, parts = (size_t)(o->idat_parts > 0 ? o->idat_parts : 1), at = 0;
    ch_buf_init(f);
    ch_buf_put(f, sig, 8);
    memset(ihdr, 0, sizeof ihdr);
    ihdr[0] = (uint8_t)(o->w >> 24), ihdr[1] = (uint8_t)(o->w >> 16), ihdr[2] = (uint8_t)(o->w >> 8), ihdr[3] = (uint8_t)o->w;
    ihdr[4] = (uint8_t)(o->h >> 24), ihdr[5] = (uint8_t)(o->h >> 16), ihdr[6] = (uint8_t)(o->h >> 8), ihdr[7] = (uint8_t)o->h;
    ihdr[8] = (uint8_t)o->depth;
    ihdr[9] = (uint8_t)o->ctype;
    ihdr[12] = (uint8_t)o->interlace;
    chunk(f, "IHDR", ihdr, o->ihdr_len ? (size_t)o->ihdr_len : 13, 0);
    if (o->ancillary)
        chunk(f, "tEXt", (const uint8_t *)"Comment\0made by the test", 24, 0);
    if (o->unknown_critical)
        chunk(f, "ABCD", (const uint8_t *)"x", 1, 0);
    if (o->huge_chunk) {
        put32(f, 0x7FFFFFF0u);
        ch_buf_put(f, "zzzz", 4);
    }
    ch_buf_init(&raw);
    filter_rows(px, 32, 32, bpp, o->filters, &raw);
    ch_buf_init(&z);
    zlib_stream(raw.p, raw.len, o, &z);
    if (!o->drop_idat)
        for (part = 0; part < parts; part++) {
            size_t k = part + 1 == parts ? z.len - at : z.len / parts;
            chunk(f, "IDAT", z.p + at, k, o->bad_crc && part == 0);
            at += k;
        }
    chunk(f, "IEND", NULL, 0, 0);
    if (o->trailing)
        ch_buf_put(f, "junk", 4);
    if (o->cut_at > 0 && (size_t)o->cut_at < f->len)
        f->len = (size_t)o->cut_at;
    ch_buf_free(&raw);
    ch_buf_free(&z);
}

static png_opts base_opts(int ctype)
{
    png_opts o;
    memset(&o, 0, sizeof o);
    o.ctype = ctype;
    o.depth = 8;
    o.w = o.h = 32;
    return o;
}

/* ------------------------------------------------------------------ the synthetic picture
 * Left upper quarter (x < 16, y < 16): red FF0000. Right upper: transparent (colour 0C2238 under it).
 * Left lower: black. Right lower (x, y >= 16): the 2 x 2 blocks, by the small pixel (sx, sy) = (x/2, y/2),
 * kind (sx + sy) % 4:
 *   0: all four 0000FF
 *   1: the two upper pixels FFFFFF, the two lower transparent
 *   2: only the upper left pixel FFFF00 is opaque
 *   3: the upper left 0A0A0A and the upper right 0B0B0B opaque, the lower two transparent
 */
static void synth(uint8_t *px /* RGBA */)
{
    int x, y;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            uint8_t *p = px + 4 * (32 * y + x);
            p[0] = p[1] = p[2] = 0;
            p[3] = 255;
            if (x < 16 && y < 16) {
                p[0] = 0xFF;
            } else if (x >= 16 && y < 16) {
                p[0] = 0x0C, p[1] = 0x22, p[2] = 0x38, p[3] = 0;
            } else if (x >= 16) {
                int kind = ((x / 2) + (y / 2)) % 4, dx = x & 1, dy = y & 1;
                p[3] = 0;
                if (kind == 0) {
                    p[2] = 0xFF, p[3] = 255;
                } else if (kind == 1 && dy == 0) {
                    p[0] = p[1] = p[2] = 0xFF, p[3] = 255;
                } else if (kind == 2 && dx == 0 && dy == 0) {
                    p[0] = p[1] = 0xFF, p[3] = 255;
                } else if (kind == 3 && dy == 0) {
                    p[0] = p[1] = p[2] = (uint8_t)(dx ? 0x0B : 0x0A), p[3] = 255;
                }
            }
        }
}

/* Expected results, written out from the description above (not by the converter's rules): for each of the
 * big pictures' areas the index in the 256 table, the 16 table, whether black, whether opaque. */
typedef struct {
    int i8, i4, black, opaque;
} want_px;

static want_px big_want(int x, int y)
{
    want_px w;
    memset(&w, 0, sizeof w);
    if (x < 16 && y < 16) {
        w.i8 = 35, w.i4 = 3, w.black = 1, w.opaque = 1;     /* FF0000: cube 35; nearest of 16: DD0806 */
    } else if (x >= 16 && y < 16) {
        /* transparent */
    } else if (x < 16) {
        w.i8 = 255, w.i4 = 15, w.black = 1, w.opaque = 1;   /* 000000 */
    } else {
        int kind = ((x / 2) + (y / 2)) % 4, dx = x & 1, dy = y & 1;
        if (kind == 0) {
            w.i8 = 210, w.i4 = 6, w.black = 1, w.opaque = 1; /* 0000FF: cube 210; nearest of 16: 0000D4 */
        } else if (kind == 1 && dy == 0) {
            w.i8 = 0, w.i4 = 0, w.black = 0, w.opaque = 1;   /* FFFFFF */
        } else if (kind == 2 && dx == 0 && dy == 0) {
            w.i8 = 5, w.i4 = 1, w.black = 0, w.opaque = 1;   /* FFFF00: cube 5; 16 table FCF305 */
        } else if (kind == 3 && dy == 0) {
            w.i8 = 254, w.i4 = 15, w.black = 1, w.opaque = 1; /* 0A0A0A and 0B0B0B: grey ramp 111111 */
        }
    }
    return w;
}

/* The 16 x 16 pictures: the same areas, per small pixel. kind 1: two opaque, white. kind 2: one opaque: transparent.
 * kind 3: two opaque, 0A and 0B: the average 10.5 goes up to 0B: grey ramp 111111. */
static want_px small_want(int sx, int sy)
{
    want_px w;
    memset(&w, 0, sizeof w);
    if (sx < 8 && sy < 8) {
        w.i8 = 35, w.i4 = 3, w.black = 1, w.opaque = 1;
    } else if (sx >= 8 && sy < 8) {
    } else if (sx < 8) {
        w.i8 = 255, w.i4 = 15, w.black = 1, w.opaque = 1;
    } else {
        int kind = (sx + sy) % 4;
        if (kind == 0)
            w.i8 = 210, w.i4 = 6, w.black = 1, w.opaque = 1;
        else if (kind == 1)
            w.i8 = 0, w.i4 = 0, w.black = 0, w.opaque = 1;
        else if (kind == 3)
            w.i8 = 254, w.i4 = 15, w.black = 1, w.opaque = 1;
    }
    return w;
}

static void expect_bitmaps(const uint8_t *icn, const uint8_t *icl4, const uint8_t *icl8, int side, int small)
{
    int x, y, n = side * side;
    for (y = 0; y < side; y++)
        for (x = 0; x < side; x++) {
            int i = y * side + x;
            want_px w = small ? small_want(x, y) : big_want(x, y);
            uint8_t bit = (uint8_t)(0x80 >> (i & 7));
            CHECK(((icn[i / 8] & bit) != 0) == w.black);
            CHECK(((icn[n / 8 + i / 8] & bit) != 0) == w.opaque);
            CHECK(((icl4[i / 2] >> ((i & 1) ? 0 : 4)) & 15) == w.i4);
            CHECK(icl8[i] == w.i8);
        }
}

/* ------------------------------------------------------------------ running mkicon */

static char g_png[1100], g_out[1100], g_log[1100];

static int run(const char *args)
{
    char cmd[8192];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s\" 2>&1\"", g_tool, args, g_log);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s\" 2>&1", g_tool, args, g_log);
#endif
    return system(cmd);
}

static int convert_png(const ch_buf *png)
{
    char args[3300];
    static const char *const names[6] = {"ICN#.dat", "icl4.dat", "icl8.dat", "ics#.dat", "ics4.dat", "ics8.dat"};
    int i;
    for (i = 0; i < 6; i++) {
        char p[1200];
        snprintf(p, sizeof p, "%s/%s", g_out, names[i]);
        remove(p);
    }
    if (ch_write_file(g_png, png->p, png->len) != 0)
        return -1;
    snprintf(args, sizeof args, "--png \"%s\" \"%s\"", g_png, g_out);
    return run(args);
}

static int read_out(const char *name, size_t want, ch_buf *b)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", g_out, name);
    if (ch_read_file(p, b) != 0)
        return 0;
    if (b->len != want) {
        ch_buf_free(b);
        return 0;
    }
    return 1;
}

static int no_output(void)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/icl8.dat", g_out);
    return !ch_path_exists(p);
}

/* The log of the last run holds the text. */
static int log_has(const char *text)
{
    ch_buf b;
    int found;
    if (ch_read_file(g_log, &b) != 0)
        return 0;
    ch_buf_put(&b, "", 1);
    found = strstr((const char *)b.p, text) != NULL;
    ch_buf_free(&b);
    return found;
}

/* ------------------------------------------------------------------ the decoder, called directly */

static int decode(const ch_buf *png, uint8_t rgba[kPngPixels * 4], char *err)
{
    return png_read_32(png->p, png->len, rgba, err, 256);
}

static int same_pixels(const uint8_t *rgba, const uint8_t *src, int has_alpha)
{
    int i, k;
    for (i = 0; i < kPngPixels; i++) {
        for (k = 0; k < 3; k++)
            if (rgba[4 * i + k] != src[(has_alpha ? 4 : 3) * i + k])
                return 0;
        if (rgba[4 * i + 3] != (has_alpha ? src[4 * i + 3] : 255))
            return 0;
    }
    return 1;
}

static void test_decoder_good(void)
{
    static uint8_t rgba[4096], rgb[3072], out[4096];
    ch_buf png;
    char err[256];
    int i, ct, df, fl, parts;

    synth(rgba);
    for (i = 0; i < 1024; i++) {
        rgb[3 * i] = (uint8_t)(rgba[4 * i] ^ (i * 7));
        rgb[3 * i + 1] = (uint8_t)(rgba[4 * i + 1] + i);
        rgb[3 * i + 2] = (uint8_t)(rgba[4 * i + 2] * 3 + (i >> 3));
    }
    for (ct = 2; ct <= 6; ct += 4)
        for (df = 0; df < 2; df++)
            for (fl = 0; fl < 2; fl++)
                for (parts = 1; parts <= 3; parts += 2) {
                    png_opts o = base_opts(ct);
                    char what[64];
                    snprintf(what, sizeof what, "good type %d deflate %d filters %d parts %d", ct, df, fl, parts);
                    g_case = what;
                    o.deflate = df;
                    o.filters = fl;
                    o.idat_parts = parts;
                    o.ancillary = (parts == 3);
                    make_png(ct == 6 ? rgba : rgb, &o, &png);
                    err[0] = 0;
                    CHECK(decode(&png, out, err) == 0);
                    CHECK(same_pixels(out, ct == 6 ? rgba : rgb, ct == 6));
                    ch_buf_free(&png);
                }
    /* the same bytes with the original filter-0 stored layout, written out by hand once: a 32 x 32 RGB picture of
     * one colour is easy to hold in the head */
    g_case = "stored, hand-checked";
    memset(rgb, 0x40, sizeof rgb);
    {
        png_opts o = base_opts(2);
        make_png(rgb, &o, &png);
        CHECK(png.len > 3104 + 8);
        CHECK(decode(&png, out, err) == 0);
        for (i = 0; i < 1024; i++)
            CHECK(out[4 * i] == 0x40 && out[4 * i + 1] == 0x40 && out[4 * i + 2] == 0x40 && out[4 * i + 3] == 255);
        ch_buf_free(&png);
    }
}

static void refuse_case(const char *what, int ct, png_opts o, const uint8_t *px, const char *message)
{
    ch_buf png;
    static uint8_t out[4096];
    char err[256];
    (void)ct;
    g_case = what;
    make_png(px, &o, &png);
    err[0] = 0;
    CHECK(decode(&png, out, err) != 0);
    if (message != NULL && strstr(err, message) == NULL)
        fprintf(stderr, "FAIL (%s): the message is \"%s\", not one with \"%s\"\n", what, err, message), failures++;
    ch_buf_free(&png);
}

static void test_decoder_refusals(void)
{
    static uint8_t rgba[4096];
    png_opts o;
    ch_buf png;
    static uint8_t out[4096];
    char err[256];

    synth(rgba);
    o = base_opts(6); o.w = 16; o.h = 16;
    refuse_case("16 x 16", 6, o, rgba, "32 x 32");
    o = base_opts(6); o.w = 33;
    refuse_case("33 wide", 6, o, rgba, "32 x 32");
    o = base_opts(6); o.depth = 16;
    refuse_case("16 bits", 6, o, rgba, "8 bits");
    o = base_opts(3);
    refuse_case("palette", 3, o, rgba, "palette");
    o = base_opts(0);
    refuse_case("grey", 0, o, rgba, "colour type");
    o = base_opts(6); o.interlace = 1;
    refuse_case("interlaced", 6, o, rgba, "interlace");
    o = base_opts(6); o.bad_crc = 1;
    refuse_case("bad CRC", 6, o, rgba, "CRC");
    o = base_opts(6); o.bad_adler = 1;
    refuse_case("bad Adler-32", 6, o, rgba, "Adler");
    o = base_opts(6); o.bad_adler = 1; o.deflate = 1;
    refuse_case("bad Adler-32, fixed", 6, o, rgba, "Adler");
    o = base_opts(6); o.bad_header = 1;
    refuse_case("bad zlib header", 6, o, rgba, "zlib");
    o = base_opts(6); o.drop_idat = 1;
    refuse_case("no IDAT", 6, o, rgba, "no IDAT");
    o = base_opts(6); o.huge_chunk = 1;
    refuse_case("oversized chunk", 6, o, rgba, "longer than the file");
    o = base_opts(6); o.unknown_critical = 1;
    refuse_case("unknown critical chunk", 6, o, rgba, "critical");
    o = base_opts(6); o.stored_bad_nlen = 1;
    refuse_case("stored block with a wrong length check", 6, o, rgba, "damaged");
    o = base_opts(6); o.ihdr_len = 12;
    refuse_case("short IHDR", 6, o, rgba, "IHDR");
    o = base_opts(6); o.cut_at = 36;
    refuse_case("truncated file", 6, o, rgba, "truncated");
    o = base_opts(6); o.cut_at = 200;
    refuse_case("chunk cut off by the end of the file", 6, o, rgba, "longer than the file");
    o = base_opts(6); o.cut_at = 50; o.deflate = 1;
    refuse_case("truncated file, early", 6, o, rgba, NULL);

    /* a stream that ends inside the compressed data, with a good CRC on the chunk: cut the zlib stream itself */
    g_case = "zlib stream cut short";
    {
        ch_buf z, raw, f;
        static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        uint8_t ihdr[13] = {0, 0, 0, 32, 0, 0, 0, 32, 8, 6, 0, 0, 0};
        png_opts z0 = base_opts(6);
        ch_buf_init(&raw);
        filter_rows(rgba, 32, 32, 4, 0, &raw);
        ch_buf_init(&z);
        zlib_stream(raw.p, raw.len, &z0, &z);
        ch_buf_init(&f);
        ch_buf_put(&f, sig, 8);
        chunk(&f, "IHDR", ihdr, 13, 0);
        chunk(&f, "IDAT", z.p, z.len / 2, 0);
        chunk(&f, "IEND", NULL, 0, 0);
        err[0] = 0;
        CHECK(decode(&f, out, err) != 0);
        CHECK(strstr(err, "ends too soon") != NULL);
        ch_buf_free(&f);
        ch_buf_free(&z);
        ch_buf_free(&raw);
    }
    /* data for fewer than 32 rows */
    g_case = "too few rows";
    {
        ch_buf z, raw, f;
        static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        uint8_t ihdr[13] = {0, 0, 0, 32, 0, 0, 0, 32, 8, 6, 0, 0, 0};
        png_opts z0 = base_opts(6);
        ch_buf_init(&raw);
        filter_rows(rgba, 32, 32, 4, 0, &raw);
        raw.len -= 129;
        ch_buf_init(&z);
        zlib_stream(raw.p, raw.len, &z0, &z);
        ch_buf_init(&f);
        ch_buf_put(&f, sig, 8);
        chunk(&f, "IHDR", ihdr, 13, 0);
        chunk(&f, "IDAT", z.p, z.len, 0);
        chunk(&f, "IEND", NULL, 0, 0);
        CHECK(decode(&f, out, err) != 0);
        ch_buf_free(&f);
        ch_buf_free(&z);
        ch_buf_free(&raw);
    }
    /* more data than 32 rows are: the bound holds */
    g_case = "too many rows";
    {
        ch_buf z, raw, f;
        static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        uint8_t ihdr[13] = {0, 0, 0, 32, 0, 0, 0, 32, 8, 6, 0, 0, 0};
        png_opts z0 = base_opts(6);
        ch_buf_init(&raw);
        filter_rows(rgba, 32, 32, 4, 0, &raw);
        ch_buf_zero(&raw, 129);
        ch_buf_init(&z);
        zlib_stream(raw.p, raw.len, &z0, &z);
        ch_buf_init(&f);
        ch_buf_put(&f, sig, 8);
        chunk(&f, "IHDR", ihdr, 13, 0);
        chunk(&f, "IDAT", z.p, z.len, 0);
        chunk(&f, "IEND", NULL, 0, 0);
        err[0] = 0;
        CHECK(decode(&f, out, err) != 0);
        CHECK(strstr(err, "more data") != NULL);
        ch_buf_free(&f);
        ch_buf_free(&z);
        ch_buf_free(&raw);
    }
    g_case = "not a PNG";
    ch_buf_init(&png);
    ch_buf_put(&png, "GIF89a not a png at all", 23);
    CHECK(decode(&png, out, err) != 0);
    ch_buf_free(&png);
    g_case = "empty";
    ch_buf_init(&png);
    CHECK(png_read_32(png.p, 0, out, err, sizeof err) != 0);
    /* a reserved block type */
    g_case = "block type 3";
    {
        uint8_t z[] = {0x78, 0x01, 0x07, 0, 0, 0, 0, 1};
        size_t n;
        CHECK(png_zlib_inflate(z, sizeof z, out, sizeof out, &n, err, sizeof err) != 0);
    }
    /* a distance that reaches back before the start (fixed block: literal-less, match first) */
    g_case = "distance before the start";
    {
        ch_buf z;
        bits b;
        size_t n;
        ch_buf_init(&z);
        ch_buf_u8(&z, 0x78);
        ch_buf_u8(&z, 0x01);
        b.out = &z; b.acc = 0; b.n = 0;
        put_bits(&b, 1, 1);
        put_bits(&b, 1, 2);
        fixed_symbol(&b, 257);
        put_code(&b, 0, 5);
        fixed_symbol(&b, 256);
        if (b.n) ch_buf_u8(&z, (uint8_t)b.acc);
        put32(&z, 1);
        CHECK(png_zlib_inflate(z.p, z.len, out, sizeof out, &n, err, sizeof err) != 0);
        CHECK(strstr(err, "before") != NULL);
        ch_buf_free(&z);
    }
}

/* ------------------------------------------------------------------ the converter */

static void test_synthetic(void)
{
    static uint8_t rgba[4096];
    ch_buf png, b4, b8, bn, s4, s8, sn;
    png_opts o = base_opts(6);
    int df;
    g_case = "synthetic picture";
    synth(rgba);
    for (df = 0; df < 2; df++) {
        o.deflate = df;
        o.filters = 1;
        make_png(rgba, &o, &png);
        CHECK(convert_png(&png) == 0);
        ch_buf_free(&png);
        CHECK(read_out("ICN#.dat", 256, &bn));
        CHECK(read_out("icl4.dat", 512, &b4));
        CHECK(read_out("icl8.dat", 1024, &b8));
        CHECK(read_out("ics#.dat", 64, &sn));
        CHECK(read_out("ics4.dat", 128, &s4));
        CHECK(read_out("ics8.dat", 256, &s8));
        if (bn.len == 256 && b4.len == 512 && b8.len == 1024 && sn.len == 64 && s4.len == 128 && s8.len == 256) {
            expect_bitmaps(bn.p, b4.p, b8.p, 32, 0);
            expect_bitmaps(sn.p, s4.p, s8.p, 16, 1);
            /* a few bytes by hand: the first row of the 16 x 16 icl8 is 8 x 35 (red) and 8 x 0 (transparent);
             * the last row 8 x 255 (black) then kinds (8+15)%4 = 3 .. : sx = 8..15, sy = 15: kinds 3,0,1,2,3,0,1,2 */
            CHECK(memcmp(s8.p, "\x23\x23\x23\x23\x23\x23\x23\x23\0\0\0\0\0\0\0\0", 16) == 0);
            CHECK(memcmp(s8.p + 240, "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFE\xD2\x00\x00\xFE\xD2\x00\x00", 16) == 0);
            /* the 1-bit picture of the first small row: 8 black pixels, then 8 empty; its mask the same */
            CHECK(sn.p[0] == 0xFF && sn.p[1] == 0x00 && sn.p[32] == 0xFF && sn.p[33] == 0x00);
        }
        ch_buf_free(&bn); ch_buf_free(&b4); ch_buf_free(&b8); ch_buf_free(&sn); ch_buf_free(&s4); ch_buf_free(&s8);
    }
}

static void test_cli_refusal(void)
{
    static uint8_t rgba[4096];
    png_opts o = base_opts(6);
    ch_buf png;
    g_case = "CLI refuses a bad PNG, writes nothing";
    synth(rgba);
    o.bad_crc = 1;
    make_png(rgba, &o, &png);
    CHECK(convert_png(&png) != 0);
    CHECK(no_output());
    CHECK(log_has("CRC"));
    ch_buf_free(&png);
    g_case = "CLI: a PNG that does not exist";
    {
        char args[2400];
        snprintf(args, sizeof args, "--png \"%s/nothing.png\" \"%s\"", g_dir, g_out);
        CHECK(run(args) != 0);
    }
}

/* ------------------------------------------------------------------ --list */

static char g_list[1100], g_hdr[1100];

static int make_list(const char *text)
{
    return ch_write_file(g_list, text, strlen(text)) == 0;
}

static int run_list(const char *dir)
{
    char args[4400];
    remove(g_hdr);
    snprintf(args, sizeof args, "--list \"%s\" \"%s\" \"%s\"", g_list, dir, g_hdr);
    return run(args);
}

static char *hash_of(const char *path, char out[65])
{
    ch_buf b;
    if (ch_read_file(path, &b) != 0)
        return NULL;
    ch_sha256_hex(b.p, b.len, out);
    ch_buf_free(&b);
    return out;
}

static void test_list(void)
{
    static uint8_t rgba[4096];
    png_opts o = base_opts(6);
    ch_buf png;
    char one[65], row[600], text[2400], path[1200];

    synth(rgba);
    make_png(rgba, &o, &png);
    snprintf(path, sizeof path, "%s/synth.png", g_dir);
    CHECK(ch_write_file(path, png.p, png.len) == 0);
    ch_buf_free(&png);
    CHECK(hash_of(path, one) != NULL);

    g_case = "list: good";
    snprintf(text, sizeof text, "# a comment\n\nsynth.png | Test Panel | CpTs | Somebody | %s\n", one);
    CHECK(make_list(text));
    CHECK(run_list(g_dir) == 0);
    {
        ch_buf h;
        CHECK(ch_read_file(g_hdr, &h) == 0);
        ch_buf_put(&h, "", 1);
        CHECK(strstr((const char *)h.p, "\"Test Panel\", \"CpTs\", \"Somebody\", \"synth.png\"") != NULL);
        CHECK(strstr((const char *)h.p, "#define PANEL_ICON_ROW_COUNT 1") != NULL);
        CHECK(strstr((const char *)h.p, "panel_icon_row panel_icon_rows[") != NULL);
        ch_buf_free(&h);
    }
    g_case = "list: four fields";
    snprintf(row, sizeof row, "synth.png|Test Panel|CpTs|%s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    CHECK(!ch_path_exists(g_hdr));
    CHECK(log_has("five fields"));
    g_case = "list: six fields";
    snprintf(row, sizeof row, "synth.png|Test Panel|CpTs|X|%s|more\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: creator of five characters";
    snprintf(row, sizeof row, "synth.png|Test Panel|CpTsX|Somebody|%s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    CHECK(log_has("creator"));
    g_case = "list: creator of three characters";
    snprintf(row, sizeof row, "synth.png|Test Panel|CpT|Somebody|%s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: wrong SHA-256";
    {
        char bad[65];
        memcpy(bad, one, 65);
        bad[0] = bad[0] == '0' ? '1' : '0';
        snprintf(row, sizeof row, "synth.png|Test Panel|CpTs|Somebody|%s\n", bad);
        CHECK(make_list(row));
        CHECK(run_list(g_dir) != 0);
        CHECK(!ch_path_exists(g_hdr));
        CHECK(log_has("synth.png"));
        CHECK(log_has("SHA-256"));
    }
    g_case = "list: SHA-256 of 63 digits";
    snprintf(row, sizeof row, "synth.png|Test Panel|CpTs|Somebody|%.63s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: upper-case SHA-256";
    {
        char up[65];
        size_t i;
        for (i = 0; i < 65; i++)
            up[i] = (char)(one[i] >= 'a' && one[i] <= 'f' ? one[i] - 32 : one[i]);
        snprintf(row, sizeof row, "synth.png|Test Panel|CpTs|Somebody|%s\n", up);
        CHECK(make_list(row));
        CHECK(run_list(g_dir) != 0);
    }
    g_case = "list: missing file";
    snprintf(row, sizeof row, "gone.png|Test Panel|CpTs|Somebody|%s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    CHECK(!ch_path_exists(g_hdr));
    CHECK(log_has("gone.png"));
    g_case = "list: a path in the file name";
    snprintf(row, sizeof row, "../synth.png|Test Panel|CpTs|Somebody|%s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: the same panel twice";
    snprintf(row, sizeof row, "synth.png|Test Panel|CpTs|Somebody|%s\nsynth.png|Test Panel|CpT2|Somebody|%s\n", one, one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: no rows";
    CHECK(make_list("# nothing\n"));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: a quote in the panel name";
    snprintf(row, sizeof row, "synth.png|Test \"Panel|CpTs|Somebody|%s\n", one);
    CHECK(make_list(row));
    CHECK(run_list(g_dir) != 0);
    g_case = "list: not a PNG behind a good hash";
    {
        char bad[1200], h2[65];
        snprintf(bad, sizeof bad, "%s/text.png", g_dir);
        CHECK(ch_write_file(bad, "just words\n", 11) == 0);
        CHECK(hash_of(bad, h2) != NULL);
        snprintf(row, sizeof row, "text.png|Test Panel|CpTs|Somebody|%s\n", h2);
        CHECK(make_list(row));
        CHECK(run_list(g_dir) != 0);
        CHECK(log_has("text.png"));
    }
}

/* ------------------------------------------------------------------ the real pictures */

static const struct {
    const char *file, *panel, *creator, *sha;
    const char *hash[6]; /* ICN# icl4 icl8 ics# ics4 ics8, worked out from the PNG by a separate script */
    const char *icl8_row16;
    int has[6], hasnt[6]; /* indices in icl8 that must / must not appear: the colours not in the system table */
} kReal[13] = {
    {"Icon-Control-Panel-Appearance.png", "Appearance", "CpAp",
     "a990c36d3ce307f739ec7ddccbf6401298883243c1a5bd2493acfaddc416f24a",
     {"2c4c73ed25a078d163c2b8b34e74e5ff5bb425dc2fb08e606a9f224f1004a944",
      "8cf540a5e2385b17a02c499b39dae200bd85f6740e0e92da40eeb97316bc3c25",
      "dafb7ebe775a5fc54223b7585ff2ce39ab34c750c4971ad1ac10b227eed8422c",
      "65319af3e24b0f99e8c767ad4520893d062d02a943936f5c26fe1f7182287b60",
      "2ea6d0e2b67f12dd3c87bd1461b0efc0de9ee0631657a7c08f47f4b843f52c82",
      "5fce5c77866fa01af55c5d5efa73bb61d4bc14cccd9ee676a7637e00a03d733b"},
     "ff00fffffffffff8fa00f6fffffffffffffffffffffffffffdfc81f9f8f6f8ff",
     {239, 170, 127, -1, -1, -1}, {84, 64, 42, -1, -1, -1}},
    {"Icon-Control-Panel-Control-Strip.png", "Control Strip", "CpCS",
     "8c5d7df4a65f2e8c51ba84445c7baa5ee95d3286a9af0bd5520bdfda20da820c",
     {"fc52d79e424c2b647a90636d6543704d0849a8fcc3069b83b8c73a20746f1def",
      "ed407d07d8570475638a6ec98a32ed9a56ac5dc8ce5ce87f351d65f2159311ce",
      "0b0f2c878b899772f0dc23f6776184f4342798ed7e62d0edf990eb47929280b7",
      "8caae807c37f77b6123652b25174bfa2805b864ee8560b3a4e040892e4aa9d8e",
      "3e2e528e3e3a8ee9b13eaa24e7d71ffcf8e410bd8bfac43004ee6a46a77e3d8e",
      "c94451fb44a5c8ba17978550bca29153a479a680378f18825a3469ecf55b51d5"},
     "ff00f6f6f6f6f6ffff2b2b2b2b2b2b2b2bf9fd00f7f7f7f7f7f6f6f6f6f6f8ff",
     {-1, -1, -1, -1, -1, -1}, {239, 170, 127, 84, 64, 42}},
    {"Icon-Control-Panel-Extensions-Manager.png", "Extensions Manager", "CpXM",
     "046083e811dda8e6cc04039bd1306f79d381b8ce266ff13b3e09113dc1f2530a",
     {"f8d5273b1c6db9c856f07bf87dfd259b93a000b87639023f0295a4c0ff47ced2",
      "e7133957288738632a71b41a2b95e43c57660ac836cd24cd8dd32f66ce9f8546",
      "f169e4dcf1088849a1df995fab6a6fa687befc6943c3f728551ae844dc0f9bbf",
      "21fa42d7db7b8ab290d5555ffe67aabdbfcb2bbd04d688fa036293465413ccb3",
      "0be35a1806cb1f409d8ffec7fd1e319596f257cfb7d8e0aed39607ebebd59782",
      "11ac45bcdada718e3ce9e309264425b619a5758bb424486ccbb0bab3475990e3"},
     "ff00f6f6f6f8f8f8f8f8f8f8fd002a405440542a54fdf8f6f6f6f6f6f6f6f8ff",
     {127, 84, 64, 42, -1, -1}, {239, 170, -1, -1, -1, -1}},
    {"Icon-Control-Panel-File-Exchange.png", "File Exchange", "CpFX",
     "4055c04a290c56a1c37540ae127d198518d0ddac5e27e0a38f1d60f6cab0cd69",
     {"de4caabea78fdc9d667467ccf6f9590947011a8fb24f2b23576d3a5911681f7d",
      "92e8b61ab3256517c462b2b39cc6b129cbc844bc60dc2219cf682f18f10f58ee",
      "4ff4b7c39ac3cc240174c96cde2d6b873b7a6ad94f43302776be6302d8b3b5e6",
      "33e24534c4325709de7200ae8aa0ce36a850a02b15b44e359bde21f95e1cc7cb",
      "aab08bf4343e5e5fc3c32409d65eab1022d2decc1e3a02d23b60578650fc66ff",
      "02f0bf246fd85c44f9e6257e94565dfbd176388d40d47ceca4165e830435bfa9"},
     "ff00f9f6000000000000fff5f5f5f5f5f5f5f5f5f5f5fff8f8f6f6f6f6f6f6ff",
     {-1, -1, -1, -1, -1, -1}, {239, 170, 127, 84, 64, 42}},
    {"Icon-Control-Panel-Keyboard.png", "Keyboard", "CpKb",
     "3e52ad3e7fd20d965d12168eedce1c913eb041df6592ec5d37ea8b6ee9cc6dbe",
     {"60061bdc72ff198519a72d9e8f0e118b2b202b0a7f0f034e4ff855a59cc9f267",
      "6a476c4bd666328b37e60d22c9a5ea027c55119d21b8614e54ec84801159ff7d",
      "4e538e6ea6130aae8c88e1aad923b2b0ea76c8bbef49b4b3c94a2c4c1901c028",
      "b1b1954f49b23ec53f526183d060570b54fc18db5eb104987c6a179cb6f4e462",
      "e27830b74a67b603652b4ee2485a37d2623850aa65dac1b220674f852e03ba78",
      "e3b84c0217b8bae69801a839cd8e0ce200fcfef4cb134f8cf6a510291fe07a38"},
     "fff6fc002b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b56fffaf6ff",
     {64, -1, -1, -1, -1, -1}, {239, 170, 127, 84, 42, -1}},
    {"Icon-Control-Panel-Keychain-Access.png", "Keychain Access", "CpKC",
     "4c464e055e563d157a0c831c44f129b417d6f3456867c037b888a3d3806e55c9",
     {"a697b44914b160b06fc941b8abe6bcaa8f9d594d8102f38781215cfa31f377cb",
      "5be15cd1cf85857d0f1d80f1e7ccd0e6db02228988cb0168e8243bda3192d6c9",
      "3bfca55b92ff37d9b6b5b68b9fda7dbeb02929dd1b706a7dafa567ae9ae31c42",
      "7d09e99e7bd2f732b9546fea76a133423d68170f84fd5994b45f580f4c3770da",
      "2b68d50df7f58c23fcb7b3393ab18faf02f13ca57d604567dc4f63d7ca1ab70d",
      "e682fe20fa66581b075c28e7386893680710c789906cb7ba1cac06f2a7ccf4df"},
     "ff00fffffffffff8fa00f6f6f6f6f6f6fff8fff6f6f6ffe0e0f6fff6f6f6f6ff",
     {224, -1, -1, -1, -1, -1}, {239, 170, 127, 84, 64, 42}},
    {"Icon-Control-Panel-Apple-Menu-Options.png", "Apple Menu Options", "CpAM",
     "f34a1970510617bfb93a94a441e063faece0beb8fd0a62e75237d7262661e2fd",
     {"df53027f24f7af77a5a059dc6223392897c05c384830129cf2f3fa4621fec687",
      "53574c0338ef2495390314396552044482ce7f4950907df18411d44c327b7c94",
      "cc888eb3b742022b5aad08101e9e290f128849d4944c01a4e33e95f1b0abdc86",
      "1e78309f160ad58c49b879822ef1f407cc99fb2de1da531ffbb977825d70e834",
      "7f36c7befb1ecb6ad62b787d0abe8d6f613f78d56b90db858fa8a5e4be91a685",
      "99fbd4c2aefe652318fda067b6dc862b807a1e51ced81ea4d7b1c16249c3f3bc"},
     "ff002b2b2b2bff00ffffffffffff000000ff00000000000000ff2b2b2b2b2bff",
     {64, 118, -1, -1, -1, -1}, {239, 170, 127, 84, 42, -1}},
    {"Icon-Control-Panel-TCP-IP.png", "TCP/IP", "CpTC",
     "9d0e18c2ae16adfbbbd17bbb475484080c5b95efa7f201d3b968635e6803ff40",
     {"adb09f85415297df90716059826755e7bafdd73501145271434a97e992ca795a",
      "443fb11442aef3f59b645cf413da903885a8c5c7ce59d5567c92b0bf414a2a9a",
      "41832072aa71a53f4fcd04f0ea42421f048272feabb823f62c51c9f87e38d222",
      "4bf9fddc8e2a39acd7d89e0251c181e0f1b51bb9fcda9b0953f948af2ea56434",
      "c8a1bf19c7cf703a4fa2ebb2aaedc2610db7b5e43bc0bdd01f84a511e247cd38",
      "44e9424db9d4ec21cb255356dfd3d14dba6d2847615bb21011577a77fb68ef20"},
     "ff00f9f60000000000000000f9fdaba5a59ca5fdfaf8f5f8f8f6f6f6f6f6f6ff",
     {72, 118, 123, 156, 165, 171}, {239, 170, 127, 84, 64, 42}},
    {"Icon-Control-Panel-Date-and-Time.png", "Date & Time", "CpDT",
     "f11653c4d781821e5ec9987bec93494a17df2e55713dbb3fb95b81b909e8153b",
     {"d74ec54b735d4427bbe675be749705abe19aad3f8145596e9b92f86794b09d8f",
      "3932ddc6eb16744dc5279619b8d78969fdd29c5c84ef08fb4b22f6a9c247b724",
      "e168807acc5b16a940fe09cfbb4be1952fec387f84f281e5337327bd88582309",
      "c63d619ebc664293c6c19654ead51dd340cdc1cd5c8fffc9501020cf4be3a5f3",
      "bbb8840269f24ffe40e316cde2f7e8be4d4f6ff65531ab43db95ee918c388e0d",
      "24a935f5986df1722cb3f98039f0e985ed68e0ebb282868ddc88a40c78c50fcf"},
     "fff6f6ffffffffffffffffffffffffffffffa6577c7a7c7c7a7a7a79797978ff",
     {-1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1}},
    {"Icon-Control-Panel-DialAssist.png", "DialAssist", "CpDA",
     "7e7aaab24fb1f3e6d77cfe6a6cd54b043fa353331db8656ba6ff677e76504e04",
     {"a7efa5b419e5a0e7df5c9e24bf99b84ef662237fba85c2ad65227a4c10f64f53",
      "d61902c4e40999ce370835a2bf72b983f9ca4be5c12525eff04889726b4ac135",
      "638b86ca9d7929609626c7162bde155274ec8f40d10638b85559425607e57e59",
      "3a20764a737a67233b4a2f286e789b8c694ceaccdee97c699872ded7da9aa4da",
      "f846473daa42b5cde8b1e3d9dd09e7be81b0016fc8a25619350c58f09b03b3b3",
      "2b2195f1462bd964126a9f5fcd44746ce320a9ad9b4a079c452c4c5dee7e9e8c"},
     "fff6f6fdfdfdfdf6f6fdfdfdfdf6f6ffff0808080808080808fffffffff6f6ff",
     {-1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1}},
    {"Icon-Control-Panel-File-Sharing.png", "File Sharing", "CpFS",
     "dd6d3544eda538d13c162e7cf73bffff6004b43d1f77d49d4cca20f422b084de",
     {"9da5da43ddb1ee981edccb673cd9a866f3f7c8b730eae5d57c25971f25a33b4e",
      "46e5e8e523fd1a23c56fe451500b3e84c4d1333aa5fcd5cadc1fbfc4df1c6f2d",
      "663ab9f2e016a7b894a812724beddcb775d5a2077e540768bcf91752f8421b11",
      "64138f90f8d66c507c0347f6dd4c36e091c0d4e123bcfd7058b82918bad84f35",
      "512d6d75978c70534a452c3567fdfa2683b656739c78ae6d0efb4d9de904a762",
      "a0ef6e786a465da22bf536352c39fb4922814a4b6e7218ed752603cf398f1d3e"},
     "fff6f6f6f6fcf5fcf6f6f6fffc7f542a2a2a2a2a2a7fff7ffffbf6f6f6f6f6ff",
     {-1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1}},
    {"Icon-Control-Panel-File-Synchronization.png", "File Synchronization", "CpSy",
     "b6215f51199a09837309559fe9c5340ab9991d763daaaa7d6b45d54bef974c23",
     {"0bc723d8964db6138d7eb2f816645d60f182532122a011f4dcb4d6c8fa31adde",
      "ccf6c4402f35eaa8be000972a04ec6974a03272614e2e08b3dcebb7bd060b3c6",
      "a2de9d74b930b482bd1fc1857682c9a2644a51f9d34c39655fb5d9f9f9468561",
      "9ccd7c8604686aee26492ffcd5fabfef5b3650bb5b1c1fa5693188d923b605f7",
      "e3adb0d26d139d7dbccb60ff29c178e758ca775b1e627e7e90157f9e492fb344",
      "1c35bfdd15db0a18b1b5837bf47f0daa6c63df03310b8fad49c2148806e0e01b"},
     "fff6f6f6f6f6ffff7f5454ff7ffffdf6f6f6f6f6ffff7f5454ff7ffffdf6f6ff",
     {-1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1}},
    {"Icon-Control-Panel-Speech.png", "Speech", "CpSp",
     "d76895542ec851968b694e58b1ae7a6fd6fdd3d8ccc912dc872ae7526679680c",
     {"c6df3f6fe19f68245cad4e3495a39a9fb39750f9cfe774ef5f7194c9e4d1bd46",
      "7f16ad7b3f7486c022b4f5ba2463830040aa3891097017cb122b8f38b6a8b502",
      "8c045f6cda75e2073967e84d7f3bc023d2af670f2661c8ce35c9634d6d745dfe",
      "ae0222983d45ea20e7c47faea5c8dad1a092b2ce074461986a3fef52143b71d4",
      "3d5b417abb11281f8a0453d5245482f4b85a77f85e09839500de582b55270a94",
      "2b366a27be35a17087b28afaf578f674c0d18dd98ffddbb8759b1413e7002c6d"},
     "ff00fffffffffff8fb00f9f8f8f72bf6f62b2b2b2bf6f62bf7f8f8f8f9f9fbff",
     {-1, -1, -1, -1, -1, -1}, {-1, -1, -1, -1, -1, -1}},
};

static void hex(const uint8_t *p, size_t n, char *out)
{
    size_t i;
    for (i = 0; i < n; i++)
        snprintf(out + 2 * i, 3, "%02x", p[i]);
}

static void test_real(void)
{
    static const char *const names[6] = {"ICN#.dat", "icl4.dat", "icl8.dat", "ics#.dat", "ics4.dat", "ics8.dat"};
    static const size_t sizes[6] = {256, 512, 1024, 64, 128, 256};
    int i, k, j;
    ch_buf list;
    char path[1200], text[2400];

    /* the list holds each row, and its hashes are those the project received */
    snprintf(path, sizeof path, "%s/contributed_icons.list", g_icons);
    CHECK(ch_read_file(path, &list) == 0);
    ch_buf_put(&list, "", 1);
    for (i = 0; i < 13; i++) {
        char h[65], want[600];
        g_case = kReal[i].file;
        snprintf(path, sizeof path, "%s/%s", g_icons, kReal[i].file);
        CHECK(hash_of(path, h) != NULL);
        CHECK(strcmp(h, kReal[i].sha) == 0);
        snprintf(want, sizeof want, "%s|%s|%s|a contributor|%s\n", kReal[i].file, kReal[i].panel, kReal[i].creator,
                 kReal[i].sha);
        CHECK(strstr((const char *)list.p, want) != NULL);

        snprintf(text, sizeof text, "--png \"%s\" \"%s\"", path, g_out);
        for (k = 0; k < 6; k++) {
            char p[1200];
            snprintf(p, sizeof p, "%s/%s", g_out, names[k]);
            remove(p);
        }
        CHECK(run(text) == 0);
        for (k = 0; k < 6; k++) {
            ch_buf b;
            char hh[65];
            CHECK(read_out(names[k], sizes[k], &b));
            if (b.len == sizes[k]) {
                ch_sha256_hex(b.p, b.len, hh);
                if (strcmp(hh, kReal[i].hash[k]) != 0)
                    fprintf(stderr, "FAIL (%s): %s is %s, not %s\n", kReal[i].file, names[k], hh, kReal[i].hash[k]), failures++;
                if (k == 2) {
                    char row[80];
                    hex(b.p + 16 * 32, 32, row);
                    CHECK(strcmp(row, kReal[i].icl8_row16) == 0);
                    CHECK(memcmp(b.p, "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF"
                                      "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 32) == 0); /* first row */
                    CHECK(memcmp(b.p + 992, b.p, 32) == 0); /* last row */
                    for (j = 0; j < 6; j++) {
                        int has = 0, hasnt = 0;
                        size_t q;
                        for (q = 0; q < 1024; q++) {
                            if (kReal[i].has[j] >= 0 && b.p[q] == kReal[i].has[j])
                                has = 1;
                            if (kReal[i].hasnt[j] >= 0 && b.p[q] == kReal[i].hasnt[j])
                                hasnt = 1;
                        }
                        if (kReal[i].has[j] >= 0)
                            CHECK(has);
                        CHECK(!hasnt);
                    }
                    /* every pixel is opaque: the mask of ICN# is all set */
                }
                ch_buf_free(&b);
            }
        }
        {
            ch_buf icn;
            CHECK(read_out("ICN#.dat", 256, &icn));
            if (icn.len == 256)
                for (k = 128; k < 256; k++)
                    CHECK(icn.p[k] == 0xFF);
            ch_buf_free(&icn);
        }
    }
    ch_buf_free(&list);
}

/* the data that goldenpatch compiles is what the converter makes now */
static void test_header_current(void)
{
    ch_buf now, kept;
    char list[1200];
    g_case = "panel_icons_data.h is current";
    snprintf(list, sizeof list, "%s/contributed_icons.list", g_icons);
    {
        char args[4400];
        remove(g_hdr);
        snprintf(args, sizeof args, "--list \"%s\" \"%s\" \"%s\"", list, g_icons, g_hdr);
        CHECK(run(args) == 0);
    }
    CHECK(ch_read_file(g_hdr, &now) == 0);
    CHECK(ch_read_file(g_header, &kept) == 0);
    if (now.len != kept.len || memcmp(now.p, kept.p, now.len) != 0)
        fprintf(stderr, "FAIL: %s is not what mkicon --list makes from the list and the pictures; run\n"
                        "  mkicon --list %s %s %s\n", g_header, list, g_icons, g_header), failures++;
    ch_buf_free(&now);
    ch_buf_free(&kept);
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: test_mkicon_png <mkicon binary> <scratch dir> <contributed_icons dir> <panel_icons_data.h>\n");
        return 2;
    }
    ch_set_progname("test_mkicon_png");
    g_tool = argv[1];
    g_dir = argv[2];
    g_icons = argv[3];
    g_header = argv[4];
    if (ch_mkdirs(g_dir) != 0)
        ch_die("cannot create %s", g_dir);
    snprintf(g_png, sizeof g_png, "%s/in.png", g_dir);
    snprintf(g_out, sizeof g_out, "%s/out", g_dir);
    snprintf(g_log, sizeof g_log, "%s/log.txt", g_dir);
    snprintf(g_list, sizeof g_list, "%s/list.txt", g_dir);
    snprintf(g_hdr, sizeof g_hdr, "%s/out.h", g_dir);
    test_decoder_good();
    test_decoder_refusals();
    test_synthetic();
    test_cli_refusal();
    test_list();
    test_real();
    test_header_current();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("test_mkicon_png: all checks passed\n");
    return 0;
}
