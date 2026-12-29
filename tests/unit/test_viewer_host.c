/*
 * test_viewer_host.c: the plain C parts of "Viewer" (source/copland/system/viewer_{text,formats,pict,gif}.h):
 * text conversion and line breaking, the GIF decoder, the checks of pictures, sounds and movies, fitting.
 * Asset-free. The last part feeds mutated files to every parser; argv[1] sets the number of rounds.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../source/copland/system/viewer_text.h"
#include "../../source/copland/system/viewer_formats.h"
#include "../../source/copland/system/viewer_gif.h"

static int g_checks, g_fails;

static void check(int ok, const char *what, int line)
{
    g_checks++;
    if (!ok) {
        g_fails++;
        printf("FAIL line %d: %s\n", line, what);
    }
}
#define CHECK(x) check((x) != 0, #x, __LINE__)

/* ---- text ---- */
static size_t convert(const char *in, size_t n, uint8_t *out, int cut)
{
    memcpy(out, in, n);
    return vw_convert(out, n, vw_detect(out, n, cut));
}
#define TEXT_IS(in, want) \
    do { \
        len = convert(in, sizeof(in) - 1, buf, 0); \
        CHECK(len == sizeof(want) - 1 && memcmp(buf, want, sizeof(want) - 1) == 0); \
    } while (0)

static void text_tests(void)
{
    uint8_t buf[256], widths[256];
    uint32_t starts[16];
    size_t len, n;
    int i, more;

    TEXT_IS("one\r\ntwo\r\n", "one\rtwo\r");         /* PC line ends */
    TEXT_IS("one\ntwo\n\nx", "one\rtwo\r\rx");        /* Unix */
    TEXT_IS("one\rtwo\r", "one\rtwo\r");              /* Mac */
    TEXT_IS("\x8e t\x8e\r", "\x8e t\x8e\r");          /* Mac Roman stays */
    TEXT_IS("caf\xc3\xa9\n", "caf\x8e\r");            /* UTF-8 */
    TEXT_IS("\xef\xbb\xbf" "a\n", "a\r");             /* byte mark */
    TEXT_IS("caf\xe9 \x93q\x94 \x80\r\n", "caf\x8e \xd2q\xd3 E\r"); /* Windows-1252 */
    TEXT_IS("\xe2\x80\x93\xe2\x80\xa6\xe4\xb8\xad\n", "\xd0\xc9?\r"); /* dash, dots, no such character */
    TEXT_IS("\xff\xfe" "a\0\r\0\n\0\xe9\0", "a\r\x8e");             /* UTF-16 */
    TEXT_IS("\xfe\xff" "\0a\xd8\x3d\xde\x00\0b", "a?b");
    TEXT_IS("a\tb\x01\0c", "a\tb  c");
    len = convert("x\xc3\xa9 y\xc3", 6, buf, 1); /* cut inside a character */
    CHECK(len == 4 && memcmp(buf, "x\x8e y", 4) == 0);
    CHECK(vw_detect((const uint8_t *)"\xc0\xaf", 2, 0) != kVwUtf8); /* overlong */
    for (i = 0x80; i < 0x100; i++)
        CHECK(vw_mac_of(kVwMacHigh[i - 0x80]) == i);

    for (i = 0; i < 256; i++)
        widths[i] = 6;
    n = vw_layout((const uint8_t *)"", 0, widths, 60, 24, starts, 16, &more);
    CHECK(n == 0 && !more);
    /* 10 characters of 6 fit in 60 */
    n = vw_layout((const uint8_t *)"hello world again\rz", 19, widths, 60, 24, starts, 16, &more);
    CHECK(n == 4 && starts[0] == 0 && starts[1] == 6 && starts[2] == 12 && starts[3] == 18 && !more);
    n = vw_layout((const uint8_t *)"abcdefghijklmnopqrstuvwxy", 25, widths, 60, 24, starts, 16, &more);
    CHECK(n == 3 && starts[1] == 10 && starts[2] == 20);
    n = vw_layout((const uint8_t *)"abcdefghij\rk", 12, widths, 60, 24, starts, 16, &more);
    CHECK(n == 2 && starts[1] == 11);
    n = vw_layout((const uint8_t *)"abcdefghij    k", 15, widths, 60, 24, starts, 16, &more);
    CHECK(n == 2 && starts[1] == 14);
    n = vw_layout((const uint8_t *)"a\r\r\rb", 5, widths, 60, 24, starts, 2, &more);
    CHECK(n == 2 && more);
    n = vw_layout((const uint8_t *)"abc", 3, widths, 1, 24, starts, 16, &more); /* narrower than a character */
    CHECK(n == 3);
    CHECK(vw_advance(6, '\t', widths, 24) == 24 && vw_advance(24, '\t', widths, 24) == 48);
}

/* ---- a GIF writer for the tests: real LZW ---- */
typedef struct {
    uint8_t *p;
    size_t n;
    uint8_t block[255];
    int fill;
    uint32_t bits;
    int have;
} Out;

static void put(Out *o, int b)
{
    o->p[o->n++] = (uint8_t)b;
}
static void put16(Out *o, int v)
{
    put(o, v & 255);
    put(o, v >> 8);
}
static void flush_block(Out *o)
{
    int i;
    if (o->fill) {
        put(o, o->fill);
        for (i = 0; i < o->fill; i++)
            put(o, o->block[i]);
        o->fill = 0;
    }
}
static void code(Out *o, int c, int size)
{
    o->bits |= (uint32_t)c << o->have;
    o->have += size;
    while (o->have >= 8) {
        o->block[o->fill++] = (uint8_t)o->bits;
        o->bits >>= 8;
        o->have -= 8;
        if (o->fill == 255)
            flush_block(o);
    }
}

/* 256 colors, color i = (i, 255 - i, i / 2). */
static size_t make_gif(uint8_t *out, int w, int h, const uint8_t *dots, int interlaced, int clear, int pictures)
{
    static int16_t dict[4096][256];
    Out o;
    int i, f;

    memset(&o, 0, sizeof o);
    o.p = out;
    memcpy(out, "GIF89a", 6);
    o.n = 6;
    put16(&o, w);
    put16(&o, h);
    put(&o, 0xF7);
    put(&o, 0);
    put(&o, 0);
    for (i = 0; i < 256; i++) {
        put(&o, i);
        put(&o, 255 - i);
        put(&o, i / 2);
    }
    for (f = 0; f < pictures; f++) {
        int next = 258, size = 9, cur = -1, y = 0, pass = 0, r, x;
        if (clear >= 0) {
            put(&o, 0x21), put(&o, 0xF9), put(&o, 4), put(&o, 1);
            put16(&o, 0);
            put(&o, clear), put(&o, 0);
        }
        put(&o, 0x2C);
        put16(&o, 0), put16(&o, 0), put16(&o, w), put16(&o, h);
        put(&o, interlaced ? 0x40 : 0);
        put(&o, 8);
        memset(dict, 0, sizeof dict);
        code(&o, 256, size);
        for (r = 0; r < h; r++) {
            static const int start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
            int row = interlaced ? y : r;
            for (x = 0; x < w; x++) {
                int c = dots[(size_t)row * (size_t)w + (size_t)x];
                if (cur < 0) {
                    cur = c;
                } else if (dict[cur][c]) {
                    cur = dict[cur][c];
                } else {
                    code(&o, cur, size);
                    if (next < 4096) {
                        dict[cur][c] = (int16_t)next;
                        if (next == (1 << size))
                            size++;
                        next++;
                    } else {
                        code(&o, 256, size);
                        memset(dict, 0, sizeof dict);
                        next = 258;
                        size = 9;
                    }
                    cur = c;
                }
            }
            if (interlaced) {
                y += step[pass];
                while (y >= h && pass < 3)
                    y = start[++pass];
            }
        }
        code(&o, cur, size);
        code(&o, 257, size);
        if (o.have)
            code(&o, 0, 8 - o.have);
        flush_block(&o);
        put(&o, 0);
    }
    put(&o, 0x3B);
    return o.n;
}

static uint8_t g_dots[300 * 200], g_out[300 * 200], g_file[400000];
static VwGifWork g_work;

static void gif_tests(void)
{
    uint8_t pal[256][3];
    VwGif g;
    size_t n;
    int i, x, y, inter, ok;

    for (i = 0; i < 300 * 200; i++) /* enough variety to fill the code table and clear it */
        g_dots[i] = (uint8_t)(((unsigned)i * 2654435761u) >> 13);
    for (inter = 0; inter < 2; inter++) {
        n = make_gif(g_file, 300, 200, g_dots, inter, -1, 1);
        CHECK(vw_gif_open(g_file, n, &g) == kVwOk && g.width == 300 && g.height == 200 && g.pictures == 1 &&
              g.interlaced == inter);
        CHECK(vw_gif_decode(g_file, n, &g, 300, 200, g_out, pal, &g_work) == kVwOk);
        CHECK(memcmp(g_out, g_dots, sizeof g_dots) == 0);
        CHECK(vw_gif_decode(g_file, n, &g, 100, 50, g_out, pal, &g_work) == kVwOk);
        ok = 1;
        for (y = 0; y < 50; y++)
            for (x = 0; x < 100; x++)
                ok &= g_out[y * 100 + x] == g_dots[y * 4 * 300 + x * 3];
        CHECK(ok);
        CHECK(vw_gif_decode(g_file, n / 2, &g, 300, 200, g_out, pal, &g_work) == kVwDamaged);
    }
    n = make_gif(g_file, 4, 4, g_dots, 0, g_dots[0], 2);
    CHECK(vw_gif_open(g_file, n, &g) == kVwOk && g.pictures == 2 && g.clear == g_dots[0]);
    CHECK(vw_gif_decode(g_file, n, &g, 4, 4, g_out, pal, &g_work) == kVwOk);
    CHECK(pal[g_dots[0]][0] == 255 && pal[g_dots[0]][1] == 255 && pal[g_dots[0]][2] == 255);
    CHECK(vw_gif_open(g_file, 12, &g) == kVwDamaged);
    g_file[6] = 0xFF, g_file[7] = 0x7F;
    CHECK(vw_gif_open(g_file, n, &g) == kVwTooLarge);
}

/* ---- kinds, fitting, pictures, sounds, movies ---- */
typedef struct {
    const uint8_t *d;
    size_t n;
} Mem;
static int mem_read(void *ctx, uint32_t off, void *buf, uint32_t n)
{
    Mem *m = (Mem *)ctx;
    if (off > m->n || n > m->n - off)
        return -1;
    memcpy(buf, m->d + off, n);
    return 0;
}

/* ---- hostile files: each was accepted, or read differently from D11E4, before batch 21's review ---- */
typedef struct {
    uint8_t d[2048];
    size_t n;
} Buf;
static void pb(Buf *b, uint32_t v, int bytes)
{
    while (bytes--)
        b->d[b->n++] = (uint8_t)(v >> (8 * bytes));
}
static void pb_bytes(Buf *b, const uint8_t *s, size_t n)
{
    memcpy(b->d + b->n, s, n);
    b->n += n;
}
static void pb_fill(Buf *b, int value, size_t n)
{
    memset(b->d + b->n, value, n);
    b->n += n;
}
static void pict_open(Buf *b)
{
    b->n = 0;
    pb(b, 0, 2), pb(b, 0, 4), pb(b, 16, 2), pb(b, 16, 2), pb(b, 0x001102FFu, 4);
}
/* end opcode and check */
static int pict_end(Buf *b)
{
    size_t start;
    int frame[4];
    if (b->n & 1u)
        pb(b, 0, 1);
    pb(b, 0xFF, 2);
    return vw_pict_check(b->d, b->n, &start, frame);
}
/* a bits opcode up to its dots: 16 x 2 */
static void bits_head(Buf *b, uint32_t op, uint32_t rb, int pixmap, uint32_t pack, uint32_t type, uint32_t depth,
                      uint32_t comps)
{
    pb(b, op, 2);
    if (op == 0x9A)
        pb(b, 0xFF, 4);
    pb(b, rb | (pixmap ? 0x8000u : 0u), 2);
    pb(b, 0, 4), pb(b, 2, 2), pb(b, 16, 2);
    if (pixmap) {
        pb(b, 0, 2), pb(b, pack, 2), pb(b, 0, 4), pb(b, 72u << 16, 4), pb(b, 72u << 16, 4);
        pb(b, type, 2), pb(b, depth, 2), pb(b, comps, 2), pb(b, 8, 2), pb(b, 0, 4), pb(b, 0, 4), pb(b, 0, 4);
        if (depth <= 8) { /* D11E4 reads a color table for these, whatever the opcode */
            pb(b, 0, 4), pb(b, 0, 2), pb(b, 0, 2), pb(b, 0, 2), pb(b, 0, 2), pb(b, 0, 4);
        }
    }
    pb_fill(b, 0, 8 + 8 + 2);
}

static void pict_hostile_tests(void)
{
    static Buf b;
    static const uint8_t packed16[] = {2, 0xF1, 0x07, 2, 0xF1, 0x09};
    int r;

    /* 0x90 and 0x98 alike: D11E4 packs by rowBytes, the pixel type and the pack type, never by the opcode */
    pict_open(&b), bits_head(&b, 0x90, 16, 0, 0, 0, 1, 1), pb_bytes(&b, packed16, sizeof packed16);
    CHECK(pict_end(&b) == kVwOk);
    pict_open(&b), bits_head(&b, 0x90, 6, 0, 0, 0, 1, 1), pb_fill(&b, 0x55, 12);
    CHECK(pict_end(&b) == kVwOk);
    pict_open(&b), bits_head(&b, 0x90, 16, 0, 0, 0, 1, 1), pb_fill(&b, 0x80, 32); /* raw dots where rows are due */
    CHECK(pict_end(&b) == kVwDamaged);
    /* indexed dots with pack type 1: D11E4 still reads packed rows (pixel type 0) */
    pict_open(&b), bits_head(&b, 0x98, 16, 1, 1, 0, 8, 1), pb_fill(&b, 0xFF, 32);
    CHECK(pict_end(&b) == kVwDamaged);
    /* a row byte 0x80 is a run of 129 in D11E4's UnpackBits, not "nothing" */
    pict_open(&b), bits_head(&b, 0x98, 16, 1, 0, 0, 8, 1);
    pb(&b, 4, 1), pb(&b, 0x8000u, 2), pb(&b, 0xF100u, 2), pb(&b, 2, 1), pb(&b, 0xF100u, 2);
    CHECK(pict_end(&b) == kVwDamaged);
    /* a row that stops short of rowBytes: UnpackBits would read on */
    pict_open(&b), bits_head(&b, 0x98, 16, 1, 0, 0, 8, 1);
    pb(&b, 2, 1), pb(&b, 0xF900u, 2), pb(&b, 2, 1), pb(&b, 0xF100u, 2);
    CHECK(pict_end(&b) == kVwDamaged);
    /* direct dots, pack type 0: byte runs over rowBytes, not word runs */
    pict_open(&b), bits_head(&b, 0x9A, 32, 1, 0, 16, 16, 3), pb(&b, 3, 1), pb(&b, 0xF1u, 1), pb(&b, 0, 2);
    pb(&b, 3, 1), pb(&b, 0xF1u, 1), pb(&b, 0, 2);
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), bits_head(&b, 0x9A, 32, 1, 3, 16, 16, 3), pb(&b, 3, 1), pb(&b, 0xF1u, 1), pb(&b, 0, 2);
    pb(&b, 3, 1), pb(&b, 0xF1u, 1), pb(&b, 0, 2);
    CHECK(pict_end(&b) == kVwOk);
    /* pack type 2 reads rowBytes / 4 * 3 per row, more than the width needs */
    pict_open(&b), bits_head(&b, 0x9A, 80, 1, 2, 16, 32, 3), pb_fill(&b, 0, 96);
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), bits_head(&b, 0x9A, 80, 1, 2, 16, 32, 3), pb_fill(&b, 0, 120);
    CHECK(pict_end(&b) == kVwOk);
    /* by component: rowBytes less a quarter for three */
    pict_open(&b), bits_head(&b, 0x9A, 64, 1, 4, 16, 32, 3), pb(&b, 2, 1), pb(&b, 0xD100u, 2);
    pb(&b, 2, 1), pb(&b, 0xD100u, 2);
    CHECK(pict_end(&b) == kVwOk);
    /* rowBytes with the second bit set is a huge row to D11E4 */
    pict_open(&b), bits_head(&b, 0x90, 0x4010, 0, 0, 0, 1, 1), pb_bytes(&b, packed16, sizeof packed16);
    CHECK(pict_end(&b) == kVwDamaged);

    /* opcodes whose length D11E4 reads in its own way */
    pict_open(&b), pb(&b, 0xD0, 2), pb(&b, 0, 2), pb(&b, 0xFF, 2); /* 0xD0-0xDF: a word of length */
    r = pict_end(&b);
    CHECK(r == kVwOk);
    pict_open(&b), pb(&b, 0xD0, 2), pb(&b, 0, 4), pb(&b, 0x0098, 2);
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x11, 2), pb(&b, 1, 1); /* a second version opcode changes how the rest is read */
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x2C, 2), pb(&b, 600, 2), pb_fill(&b, 0, 600); /* the font name: 256 bytes on the stack */
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x2C, 2), pb(&b, 8, 2), pb(&b, 3, 2), pb(&b, 5, 1), pb_bytes(&b, (const uint8_t *)"Times", 5);
    CHECK(pict_end(&b) == kVwOk);
    pict_open(&b), pb(&b, 0x2C, 2), pb(&b, 4, 2), pb(&b, 3, 2), pb(&b, 200, 1), pb(&b, 0, 1); /* name too long */
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x2E, 2), pb(&b, 0, 2), pb(&b, 0, 2); /* glyph state: four bytes read anyway */
    CHECK(pict_end(&b) == kVwDamaged);
    /* a region without its end marks, a polygon with half a point */
    pict_open(&b), pb(&b, 0x89, 2); /* paint the same region: no data */
    CHECK(pict_end(&b) == kVwOk);
    pict_open(&b), pb(&b, 0x01, 2), pb(&b, 16, 2), pb(&b, 0, 4), pb(&b, 16, 2), pb(&b, 16, 2);
    pb(&b, 0, 2), pb(&b, 0, 2), pb(&b, 8, 2);
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x01, 2), pb(&b, 28, 2), pb(&b, 0, 4), pb(&b, 16, 2), pb(&b, 16, 2);
    pb(&b, 0, 2), pb(&b, 0, 2), pb(&b, 8, 2), pb(&b, 0x7FFF, 2), pb(&b, 8, 2), pb(&b, 0, 2), pb(&b, 8, 2),
        pb(&b, 0x7FFF, 2), pb(&b, 0x7FFF, 2);
    CHECK(pict_end(&b) == kVwOk);
    pict_open(&b), pb(&b, 0x70, 2), pb(&b, 12, 2), pb_fill(&b, 0, 10);
    CHECK(pict_end(&b) == kVwDamaged);
}

/* 0x8200 with one image of 16 x 16: id_size 86, then `data` */
static void quicktime_pict(Buf *b, uint32_t codec, uint32_t w, uint32_t h, uint32_t depth, uint32_t data_size,
                           const uint8_t *data, size_t n, uint32_t matte, uint32_t mask)
{
    size_t len_at, from;
    pict_open(b);
    pb(b, 0x8200, 2);
    len_at = b->n;
    pb(b, 0, 4);
    from = b->n;
    pb(b, 0, 2), pb_fill(b, 0, 36), pb(b, matte, 4), pb_fill(b, 0, 8 + 2 + 8 + 4), pb(b, mask, 4);
    pb(b, 86, 4), pb(b, codec, 4), pb_fill(b, 0, 24), pb(b, w, 2), pb(b, h, 2), pb_fill(b, 0, 8), pb(b, data_size, 4);
    pb_fill(b, 0, 34), pb(b, depth, 2), pb(b, 0xFFFFu, 2);
    pb_bytes(b, data, n);
    b->d[len_at + 2] = (uint8_t)((b->n - from) >> 8);
    b->d[len_at + 3] = (uint8_t)(b->n - from);
}

static const uint8_t kJpegHead[] = {0xFF, 0xD8, 0xFF, 0xDB, 0, 67, 0};
static const uint8_t kJpegFrame[] = {0xFF, 0xC0, 0, 11, 8, 0, 16, 0, 16, 1, 1, 0x11, 0};
static const uint8_t kJpegTail[] = {0xFF, 0xDA, 0, 8, 1, 1, 0, 0, 63, 0, 0x12, 0x34, 0xFF, 0xD9};
/* a grey baseline JPEG, 16 x 16; dqt, dht: 0 leaves the table out */
static size_t make_jpeg(Buf *b, int dqt, int dht)
{
    int i;
    b->n = 0;
    if (dqt)
        pb_bytes(b, kJpegHead, sizeof kJpegHead), pb_fill(b, 1, 64);
    else
        pb(b, 0xFFD8u, 2);
    pb_bytes(b, kJpegFrame, sizeof kJpegFrame);
    for (i = 0; dht && i < 2; i++) { /* one code of one bit, DC then AC */
        pb(b, 0xFFC4u, 2), pb(b, 20, 2), pb(b, (uint32_t)i << 4, 1), pb(b, 1, 1), pb_fill(b, 0, 15), pb(b, 0, 1);
    }
    pb_bytes(b, kJpegTail, sizeof kJpegTail);
    return b->n;
}

/* A long picture without the 512-byte header: what lies at 512 must not decide for it. */
static void bare_long_picture_test(void)
{
    static Buf b;
    pict_open(&b), pb(&b, 0x00A1, 2), pb(&b, 100, 2), pb(&b, 600, 2);
    pb_fill(&b, 0, 512 - b.n);
    pb(&b, 0, 2), pb(&b, 0, 4), pb(&b, 0x7000, 2), pb(&b, 0x7000, 2); /* a huge "frame" at 512 */
    pb_fill(&b, 0, 20 + 600 - b.n);
    CHECK(pict_end(&b) == kVwOk);
}

static void quicktime_tests(void)
{
    static Buf b, j;
    size_t n = make_jpeg(&j, 1, 1);
    const uint32_t jp = VW_CC('j', 'p', 'e', 'g'), raw = VW_CC('r', 'a', 'w', ' ');

    quicktime_pict(&b, jp, 16, 16, 40, (uint32_t)n, j.d, n, 0, 0);
    CHECK(pict_end(&b) == kVwOk);
    quicktime_pict(&b, jp, 20000, 16, 40, (uint32_t)n, j.d, n, 0, 0);
    CHECK(pict_end(&b) == kVwTooLarge);
    quicktime_pict(&b, jp, 16, 16, 40, 100000, j.d, n, 0, 0); /* data past the opcode */
    CHECK(pict_end(&b) == kVwDamaged);
    quicktime_pict(&b, jp, 16, 16, 40, (uint32_t)n, j.d, n, 0x7FFFFFFFu, 0); /* matte past the opcode */
    CHECK(pict_end(&b) == kVwDamaged);
    quicktime_pict(&b, jp, 16, 16, 40, (uint32_t)n, j.d, n, 0, 0x7FFFFFFFu); /* mask past the opcode */
    CHECK(pict_end(&b) == kVwDamaged);
    quicktime_pict(&b, jp, 16, 16, 99, (uint32_t)n, j.d, n, 0, 0);
    CHECK(pict_end(&b) == kVwDamaged);
    quicktime_pict(&b, jp, 8, 8, 40, (uint32_t)n, j.d, n, 0, 0); /* the JPEG is larger than announced */
    CHECK(pict_end(&b) == kVwDamaged);
    quicktime_pict(&b, raw, 16, 16, 32, 64, j.d, 64, 0, 0); /* plain dots: fewer than the size needs */
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x8200, 2), pb(&b, 4, 4), pb(&b, 0, 4);
    CHECK(pict_end(&b) == kVwDamaged);
    pict_open(&b), pb(&b, 0x8201, 2), pb(&b, 4, 4), pb(&b, 0, 4);
    CHECK(pict_end(&b) == kVwUnsupported);
    pict_open(&b), pb(&b, 0x8202, 2), pb(&b, 4, 4), pb(&b, 0, 4);
    CHECK(pict_end(&b) == kVwUnsupported);
    pict_open(&b), pb(&b, 0x8100, 2), pb(&b, 4, 4), pb(&b, 0, 4); /* DrawPicture skips these */
    CHECK(pict_end(&b) == kVwOk);
}

static size_t make_aiff(Buf *b, uint32_t code, uint32_t channels, uint32_t frames, uint32_t bits, uint32_t exp,
                        uint32_t mantissa, uint32_t data)
{
    uint32_t comm = code ? 24u : 18u;
    b->n = 0;
    pb(b, VW_CC('F', 'O', 'R', 'M'), 4), pb(b, 4 + 8 + comm + 16 + data, 4);
    pb(b, code ? VW_CC('A', 'I', 'F', 'C') : VW_CC('A', 'I', 'F', 'F'), 4);
    pb(b, VW_CC('C', 'O', 'M', 'M'), 4), pb(b, comm, 4), pb(b, channels, 2), pb(b, frames, 4), pb(b, bits, 2);
    pb(b, exp, 2), pb(b, mantissa, 4), pb(b, 0, 4);
    if (code)
        pb(b, code, 4), pb(b, 0, 2);
    pb(b, VW_CC('S', 'S', 'N', 'D'), 4), pb(b, 8 + data, 4), pb(b, 0, 4), pb(b, 0, 4), pb_fill(b, 1, data);
    return b->n;
}

static int aiff_of(uint32_t code, uint32_t channels, uint32_t frames, uint32_t bits, uint32_t exp, uint32_t mant,
                   uint32_t data)
{
    static Buf b;
    Mem m;
    m.n = make_aiff(&b, code, channels, frames, bits, exp, mant, data);
    m.d = b.d;
    return vw_aiff_check(mem_read, &m, (uint32_t)m.n);
}

static void aiff_hostile_tests(void)
{
    const uint32_t e = 0x400E, m = 0xAC440000u; /* 44100 */

    CHECK(aiff_of(0, 1, 2, 16, e, m, 4) == kVwOk);
    CHECK(aiff_of(0, 1, 2, 16, 0x400D, 0xADDD1746u, 4) == kVwOk); /* 22254.5454..., the Mac's own rate */
    CHECK(aiff_of(0, 1, 2, 16, 0, 0, 4) == kVwDamaged);            /* 0 */
    CHECK(aiff_of(0, 1, 2, 16, 0x7FFF, 0xC0000000u, 4) == kVwDamaged); /* not a number */
    CHECK(aiff_of(0, 1, 2, 16, 0x7FFF, 0, 4) == kVwDamaged);       /* infinite */
    CHECK(aiff_of(0, 1, 2, 16, 0xC00E, m, 4) == kVwDamaged);       /* negative */
    CHECK(aiff_of(0, 1, 2, 16, 0x400F, 0xBB800000u, 4) == kVwUnsupported); /* 96000 */
    CHECK(aiff_of(0, 1, 2, 16, 0x4005, 0xC8000000u, 4) == kVwDamaged);     /* 100 */
    CHECK(aiff_of(0, 1, 0x10000000u, 16, e, m, 4) == kVwDamaged);  /* more frames than the data holds */
    CHECK(aiff_of(0, 2, 2, 16, e, m, 4) == kVwDamaged);
    CHECK(aiff_of(VW_CC('i', 'm', 'a', '4'), 2, 3, 16, e, m, 204) == kVwOk); /* frames are packets */
    CHECK(aiff_of(VW_CC('i', 'm', 'a', '4'), 2, 4, 16, e, m, 204) == kVwDamaged);
    CHECK(aiff_of(VW_CC('u', 'l', 'a', 'w'), 1, 8, 16, e, m, 8) == kVwOk);
    CHECK(aiff_of(VW_CC('M', 'A', 'C', '6'), 1, 60, 8, e, m, 10) == kVwOk);
    CHECK(aiff_of(VW_CC('z', 'z', 'z', 'z'), 1, 2, 16, e, m, 4) == kVwUnsupported);
}

static void jpeg_hostile_tests(void)
{
    static Buf j;
    int w, h, c;
    size_t n;

#define JPEG(n) vw_jpeg_check(j.d, (n), &w, &h, &c)
    n = make_jpeg(&j, 1, 1);
    CHECK(JPEG(n) == kVwOk && w == 16 && h == 16 && c == 1);
    n = make_jpeg(&j, 0, 1);
    CHECK(JPEG(n) == kVwDamaged);
    n = make_jpeg(&j, 1, 0);
    CHECK(JPEG(n) == kVwDamaged);
    n = make_jpeg(&j, 1, 1);
    j.d[sizeof kJpegHead + 64 + 11] = 0x01; /* sampling 0 x 1 */
    CHECK(JPEG(n) == kVwDamaged);
    j.d[sizeof kJpegHead + 64 + 11] = 0x51; /* sampling 5 x 1 */
    CHECK(JPEG(n) == kVwDamaged);
    n = make_jpeg(&j, 1, 1);
    j.d[sizeof kJpegHead + 64 + 12] = 2; /* a quantization table that is not there */
    CHECK(JPEG(n) == kVwDamaged);
    n = make_jpeg(&j, 1, 1);
    j.d[n - sizeof kJpegTail + 6] = 0x11; /* Huffman tables that are not there */
    CHECK(JPEG(n) == kVwDamaged);
    n = make_jpeg(&j, 1, 1);
    j.d[n - sizeof kJpegTail + 5] = 9; /* a component the frame does not have */
    CHECK(JPEG(n) == kVwDamaged);
    n = make_jpeg(&j, 1, 1);
    j.d[n - sizeof kJpegTail - 17] = 3; /* three codes of one bit */
    CHECK(JPEG(n) == kVwDamaged);
#undef JPEG
}

/* A version 2 picture after a 512-byte header: a clip region, a painted rectangle, a comment, packed 8-bit
 * dots 16 x 2, a text. */
static const uint8_t kPict[] = {
    0, 0, 0, 0, 0, 0, 0, 32, 0, 64,                         /* size, frame */
    0x00, 0x11, 0x02, 0xFF, 0x0C, 0x00, 0xFF, 0xFE, 0, 0,   /* version, header */
    0, 72, 0, 0, 0, 72, 0, 0, 0, 0, 0, 0, 0, 32, 0, 64, 0, 0, 0, 0,
    0x00, 0x01, 0x00, 0x0A, 0, 0, 0, 0, 0, 32, 0, 64,       /* clip */
    0x00, 0x31, 0, 2, 0, 2, 0, 20, 0, 20,                   /* paint rect */
    0x00, 0xA0, 0x00, 0x64,                                 /* short comment */
    0x00, 0x98, 0x80, 0x10, 0, 0, 0, 0, 0, 2, 0, 16,        /* pixmap: rowBytes 16 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 72, 0, 0, 0, 72, 0, 0, 0, 0, 0, 8, 0, 1, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0x80, 0x00, 0x00, 0x00,                     /* color table: one entry */
    0, 0, 0xFF, 0xFF, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 2, 0, 16, 0, 0, 0, 0, 0, 2, 0, 16, 0, 0, /* source, destination, mode */
    2, 0xF1, 0x07, 2, 0xF1, 0x09,                           /* two rows: 16 dots each */
    0x00, 0x2B, 1, 1, 3, 'a', 'b', 'c',                     /* text */
    0x00, 0xFF};

static void format_tests(void)
{
    static uint8_t pict[512 + sizeof kPict];
    static const uint8_t wav[] = {'R', 'I', 'F', 'F', 40, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
                                  16, 0, 0, 0, 1, 0, 1, 0, 0x11, 0x2B, 0, 0, 0x22, 0x56, 0, 0, 2, 0, 16, 0,
                                  'd', 'a', 't', 'a', 4, 0, 0, 0, 1, 2, 3, 4};
    static const uint8_t aiff[] = {'F', 'O', 'R', 'M', 0, 0, 0, 48, 'A', 'I', 'F', 'F', 'C', 'O', 'M', 'M',
                                   0, 0, 0, 18, 0, 1, 0, 0, 0, 2, 0, 16, 0x40, 0x0D, 0xAC, 0x44, 0, 0, 0, 0, 0, 0,
                                   'S', 'S', 'N', 'D', 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4};
    static const uint8_t mov[] = {0, 0, 0, 12, 'm', 'd', 'a', 't', 1, 2, 3, 4, 0, 0, 0, 8, 'm', 'o', 'o', 'v'};
    static Buf made;
    const size_t jn = make_jpeg(&made, 1, 1), sof = sizeof kJpegHead + 64; /* where the frame marker starts */
    const uint8_t *jpeg = made.d;
    uint8_t copy[256];
    size_t start = 9, i;
    int frame[4], w = 0, h = 0, c = 0;
    Mem m;

    vw_fit(100, 50, 640, 480, &w, &h);
    CHECK(w == 100 && h == 50);
    vw_fit(1280, 480, 640, 480, &w, &h);
    CHECK(w == 640 && h == 240);
    vw_fit(100, 1000, 640, 480, &w, &h);
    CHECK(w == 48 && h == 480);
    vw_fit(8192, 1, 100, 100, &w, &h);
    CHECK(w == 100 && h == 1);

    CHECK(vw_kind_of(VW_CC('?', '?', '?', '?'), (const uint8_t *)"GIF89a", 6) == kVwGif);
    CHECK(vw_kind_of(VW_CC('T', 'E', 'X', 'T'), jpeg, jn) == kVwJpeg);
    CHECK(vw_kind_of(VW_CC('T', 'E', 'X', 'T'), (const uint8_t *)"hello", 5) == kVwText);
    CHECK(vw_kind_of(VW_CC('?', '?', '?', '?'), wav, sizeof wav) == kVwWave);
    CHECK(vw_kind_of(VW_CC('?', '?', '?', '?'), aiff, sizeof aiff) == kVwAiff);
    CHECK(vw_kind_of(VW_CC('V', 'f', 'W', ' '), jpeg, 0) == kVwAvi);
    CHECK(vw_kind_of(VW_CC('M', 'o', 'o', 'V'), mov, sizeof mov) == kVwMovie);
    CHECK(vw_kind_of(VW_CC('?', '?', '?', '?'), (const uint8_t *)"hello", 5) == kVwUnknown);

    memcpy(pict + 512, kPict, sizeof kPict);
    CHECK(vw_pict_check(pict, sizeof pict, &start, frame) == kVwOk && start == 512 && frame[2] == 32 &&
          frame[3] == 64);
    CHECK(vw_pict_check(kPict, sizeof kPict, &start, frame) == kVwOk && start == 0);
    for (i = 512; i < sizeof pict; i++) /* cut off anywhere */
        if (vw_pict_check(pict, i, &start, frame) == kVwOk)
            break;
    CHECK(i == sizeof pict);
    { /* a row that unpacks past rowBytes */
        size_t at = sizeof pict - 2 - 8 - 6 + 1;
        CHECK(pict[at] == 0xF1);
        pict[at] = 0x81;
        CHECK(vw_pict_check(pict, sizeof pict, &start, frame) == kVwDamaged);
    }

    CHECK(vw_jpeg_check(jpeg, jn, &w, &h, &c) == kVwOk && w == 16 && h == 16 && c == 1);
    CHECK(vw_jpeg_check(jpeg, jn - 2, &w, &h, &c) == kVwDamaged);
    memcpy(copy, jpeg, jn);
    copy[sof + 1] = 0xC2;
    CHECK(vw_jpeg_check(copy, jn, &w, &h, &c) == kVwUnsupported);
    copy[sof + 1] = 0xC0, copy[sof + 5] = 0xFF, copy[sof + 7] = 0xFF;
    CHECK(vw_jpeg_check(copy, jn, &w, &h, &c) == kVwTooLarge);

    m.d = wav, m.n = sizeof wav;
    CHECK(vw_wave_check(mem_read, &m, (uint32_t)m.n) == kVwOk);
    CHECK(vw_wave_check(mem_read, &m, (uint32_t)m.n - 2) == kVwDamaged);
    memcpy(copy, wav, sizeof wav);
    copy[20] = 85; /* MP3 inside */
    m.d = copy;
    CHECK(vw_wave_check(mem_read, &m, (uint32_t)m.n) == kVwUnsupported);
    m.d = aiff, m.n = sizeof aiff;
    CHECK(vw_aiff_check(mem_read, &m, (uint32_t)m.n) == kVwOk);
    CHECK(vw_aiff_check(mem_read, &m, 30) == kVwDamaged);
    m.d = mov, m.n = sizeof mov;
    CHECK(vw_movie_check(mem_read, &m, (uint32_t)m.n, 0) == kVwOk);
    CHECK(vw_movie_check(mem_read, &m, 12, 0) == kVwDamaged); /* the 'moov' is missing */
    CHECK(vw_movie_check(mem_read, &m, 12, 1) == kVwOk);
    CHECK(vw_movie_check(mem_read, &m, 0, 0) == kVwDamaged);
}

/* ---- WAVE: where the samples are (D11E4's own importer misplaces them, so Viewer reads the file itself) ---- */
static size_t put_le(uint8_t *d, uint32_t v, int n)
{
    int i;
    for (i = 0; i < n; i++)
        d[i] = (uint8_t)(v >> (8 * i));
    return (size_t)n;
}

/* RIFF WAVE with a "fmt " chunk of fmt_len bytes, `extra` bytes of a "LIST" chunk (or none), then "data". */
static size_t make_wave(uint8_t *d, uint32_t tag, uint32_t channels, uint32_t rate, uint32_t bits, uint32_t fmt_len,
                        uint32_t extra, uint32_t data_len)
{
    size_t at = 12, fmt;
    uint32_t align = channels * bits / 8;

    memcpy(d, "RIFF....WAVE", 12);
    memcpy(d + at, "fmt ", 4);
    (void)put_le(d + at + 4, fmt_len, 4);
    fmt = at + 8;
    memset(d + fmt, 0, fmt_len);
    (void)put_le(d + fmt, tag, 2);
    (void)put_le(d + fmt + 2, channels, 2);
    (void)put_le(d + fmt + 4, rate, 4);
    (void)put_le(d + fmt + 8, rate * align, 4);
    (void)put_le(d + fmt + 12, align, 2);
    (void)put_le(d + fmt + 14, bits, 2);
    if (tag == 0xFFFEu) {
        (void)put_le(d + fmt + 16, 22, 2);
        (void)put_le(d + fmt + 24, 1, 2); /* the sub-format: PCM */
    }
    at = fmt + fmt_len + (fmt_len & 1u);
    if (extra) {
        memcpy(d + at, "LIST", 4);
        (void)put_le(d + at + 4, extra, 4);
        memset(d + at + 8, 'x', extra + (extra & 1u));
        at += 8 + extra + (extra & 1u);
    }
    memcpy(d + at, "data", 4);
    (void)put_le(d + at + 4, data_len, 4);
    at += 8;
    memset(d + at, 0x80, data_len + (data_len & 1u));
    at += data_len + (data_len & 1u);
    (void)put_le(d + 4, (uint32_t)at - 8, 4);
    return at;
}

static void wave_tests(void)
{
    static uint8_t d[512];
    Mem m;
    vw_wave w = {0, 0, 0, 0, 0, 0};
    size_t n;

    m.d = d;
    /* what ffmpeg writes: a LIST chunk between the format and the samples */
    n = make_wave(d, 1, 1, 22050, 16, 16, 26, 40);
    m.n = n;
    CHECK(vw_wave_parse(mem_read, &m, (uint32_t)n, &w) == kVwOk);
    CHECK(w.data_off == n - 40 && w.data_len == 40 && w.frames == 20 && w.channels == 1 && w.bits == 16 &&
          w.rate == 22050);
    /* an 18-byte format, an odd-sized chunk, 8 bits, a half frame at the end */
    n = make_wave(d, 1, 2, 44100, 8, 18, 5, 41);
    m.n = n;
    CHECK(vw_wave_parse(mem_read, &m, (uint32_t)n, &w) == kVwOk);
    CHECK(w.data_off == n - 42 && w.data_len == 40 && w.frames == 20 && w.channels == 2 && w.bits == 8);
    n = make_wave(d, 0xFFFEu, 2, 48000, 16, 40, 0, 16);
    m.n = n;
    CHECK(vw_wave_parse(mem_read, &m, (uint32_t)n, &w) == kVwOk && w.frames == 4 && w.rate == 48000);
    /* the Sound Manager's rate is 16.16 */
    n = make_wave(d, 1, 1, 96000, 16, 16, 0, 16);
    m.n = n;
    CHECK(vw_wave_parse(mem_read, &m, (uint32_t)n, &w) == kVwUnsupported);
    n = make_wave(d, 1, 1, 8000, 16, 16, 0, 1); /* not one whole frame */
    m.n = n;
    CHECK(vw_wave_parse(mem_read, &m, (uint32_t)n, &w) == kVwDamaged);
    n = make_wave(d, 1, 1, 8000, 24, 16, 0, 12);
    m.n = n;
    CHECK(vw_wave_parse(mem_read, &m, (uint32_t)n, &w) == kVwUnsupported);
}

/* ---- mutated files: nothing may be read or written outside (run with the sanitizers) ---- */
static uint32_t g_seed = 1;
static uint32_t rnd(void)
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return g_seed;
}

static void fuzz(long rounds)
{
    enum { kBases = 10, kRoom = 4000 };
    static uint8_t base[kBases][kRoom];
    static const uint8_t region[] = {0, 28, 0, 0, 0, 0, 0, 16, 0, 16, 0, 0, 0, 0, 0, 8, 0x7F, 0xFF,
                                     0, 8, 0, 0, 0, 8, 0x7F, 0xFF, 0x7F, 0xFF};
    static const uint8_t packed[] = {2, 0xF1, 0x07, 2, 0xF1, 0x09};
    static const char wav[] = "RIFF(\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x11+\0\0\"V\0\0\2\0\x10\0data\4\0\0\0abcd";
    static Buf b, j;
    size_t len[kBases];
    long r;
    int i, k = 0;
    const size_t jn = make_jpeg(&j, 1, 1);

#define BASE(p, n) (memcpy(base[k], (p), (n)), len[k] = (n), k++)
    len[k] = make_gif(base[k], 40, 30, g_dots, 1, 3, 1), k++;
    BASE(kPict, sizeof kPict);
    BASE(wav, sizeof wav - 1);
    BASE(j.d, jn);
    quicktime_pict(&b, VW_CC('j', 'p', 'e', 'g'), 16, 16, 40, (uint32_t)jn, j.d, jn, 0, 0);
    (void)pict_end(&b);
    BASE(b.d, b.n);
    pict_open(&b), pb(&b, 0x89, 2), pb(&b, 0x01, 2), pb_bytes(&b, region, sizeof region);
    bits_head(&b, 0x90, 16, 0, 0, 0, 1, 1), pb_bytes(&b, packed, sizeof packed);
    (void)pict_end(&b);
    BASE(b.d, b.n);
    pict_open(&b), bits_head(&b, 0x9A, 64, 1, 4, 16, 32, 3), pb(&b, 2, 1), pb(&b, 0xD100u, 2);
    pb(&b, 2, 1), pb(&b, 0xD100u, 2), pb(&b, 0, 2), pb(&b, 0x2C, 2), pb(&b, 4, 2), pb(&b, 3, 2), pb(&b, 1, 1),
        pb(&b, 'a', 1);
    (void)pict_end(&b);
    BASE(b.d, b.n);
    (void)make_aiff(&b, 0, 1, 2, 16, 0x400E, 0xAC440000u, 4);
    BASE(b.d, b.n);
    (void)make_aiff(&b, VW_CC('i', 'm', 'a', '4'), 2, 2, 16, 0x400E, 0xAC440000u, 136);
    BASE(b.d, b.n);
    BASE("a\r\nb\nc\rd \xC3\xA9 text", 16);
#undef BASE
    for (i = 0; i < k; i++) { /* the undamaged files are good ones */
        size_t start;
        int frame[4];
        if (i == 1 || (i >= 4 && i <= 6))
            CHECK(vw_pict_check(base[i], len[i], &start, frame) == kVwOk);
    }
    for (r = 0; r < rounds; r++) {
        int which = (int)(rnd() % (uint32_t)k);
        size_t n = len[which];
        /* exactly n bytes on the heap, so that a sanitizer sees the first byte past them */
        uint8_t *d;
        int changes = 1 + (int)(rnd() % 6u), w, h, c, frame[4];
        size_t start;
        Mem m;
        VwGif g;
        if (rnd() % 4u == 0)
            n = rnd() % (n + 1u);
        d = (uint8_t *)malloc(n ? n : 1);
        if (!d)
            return;
        memcpy(d, base[which], n);
        for (i = 0; i < changes && n; i++) {
            size_t at = rnd() % n;
            d[at] = (uint8_t)(rnd() % 3u ? rnd() : 0xFF);
        }
        m.d = d, m.n = n;
        if (vw_gif_open(d, n, &g) == kVwOk) {
            int dw, dh;
            uint8_t pal[256][3], *out;
            vw_fit(g.width, g.height, 64, 48, &dw, &dh);
            out = (uint8_t *)malloc((size_t)dw * (size_t)dh);
            if (out)
                (void)vw_gif_decode(d, n, &g, dw, dh, out, pal, &g_work);
            free(out);
        }
        (void)vw_pict_check(d, n, &start, frame);
        (void)vw_jpeg_check(d, n, &w, &h, &c);
        {
            vw_wave wave = {0, 0, 0, 0, 0, 0};
            if (vw_wave_parse(mem_read, &m, (uint32_t)n, &wave) == kVwOk)
                CHECK(wave.frames > 0 && wave.data_off <= n && wave.data_len <= n - wave.data_off &&
                      wave.data_len == wave.frames * wave.channels * wave.bits / 8);
        }
        (void)vw_aiff_check(mem_read, &m, (uint32_t)n);
        (void)vw_movie_check(mem_read, &m, (uint32_t)n, 0);
        (void)vw_kind_of(0, d, n);
        if (n) {
            uint8_t widths[256];
            uint32_t starts[64];
            int more;
            size_t tn;
            memset(widths, (int)(rnd() % 20u), sizeof widths);
            tn = vw_convert(d, n, (int)(rnd() % 5u));
            CHECK(tn <= n);
            (void)vw_detect(d, tn, (int)(rnd() & 1u));
            (void)vw_layout(d, tn, widths, (int)(rnd() % 100u), 24, starts, 64, &more);
        }
        free(d);
    }
}

int main(int argc, char **argv)
{
    text_tests();
    gif_tests();
    format_tests();
    wave_tests();
    pict_hostile_tests();
    quicktime_tests();
    bare_long_picture_test();
    aiff_hostile_tests();
    jpeg_hostile_tests();
    fuzz(argc > 1 ? atol(argv[1]) : 3000);
    printf("viewer_host: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails != 0;
}
