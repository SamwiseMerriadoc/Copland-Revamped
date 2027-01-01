/* image.c — libcoplandhost: see include/coplandhost/image.h. Inflate follows RFC 1951, PNG the W3C
 * specification; the writer compresses with the fixed Huffman code, which is enough for screen contents. */
#include <coplandhost/image.h>

#include <stdlib.h>
#include <string.h>

#define MAX_SIDE 8192

/* ------------------------------------------------------------- inflate */

typedef struct {
    const uint8_t *p;
    size_t n, pos;
    uint32_t bits;
    int have;
    int bad;
} bitsrc;

static unsigned take(bitsrc *s, int n)
{
    unsigned v;
    while (s->have < n) {
        if (s->pos >= s->n) {
            s->bad = 1;
            return 0;
        }
        s->bits |= (uint32_t)s->p[s->pos++] << s->have;
        s->have += 8;
    }
    v = (unsigned)(s->bits & ((1u << n) - 1u));
    s->bits >>= n;
    s->have -= n;
    return v;
}

typedef struct {
    uint16_t count[16];  /* codes of each length */
    uint16_t symbol[288];
} huff;

static void build(huff *h, const uint8_t *len, int n)
{
    uint16_t offs[16];
    int i;
    memset(h->count, 0, sizeof h->count);
    memset(h->symbol, 0, sizeof h->symbol);
    for (i = 0; i < n; i++)
        h->count[len[i]]++;
    h->count[0] = 0;
    offs[0] = 0;
    for (i = 1; i < 16; i++)
        offs[i] = (uint16_t)(offs[i - 1] + h->count[i - 1]);
    for (i = 0; i < n; i++)
        if (len[i])
            h->symbol[offs[len[i]]++] = (uint16_t)i;
}

static int decode(bitsrc *s, const huff *h)
{
    int code = 0, first = 0, index = 0, l;
    for (l = 1; l < 16; l++) {
        int count = h->count[l];
        code |= (int)take(s, 1);
        if (code - first < count)
            return h->symbol[index + code - first];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    s->bad = 1;
    return -1;
}

static const uint16_t LEN_BASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43,
                                       51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t LEN_EXTRA[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                       4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t DIST_BASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257,
                                        385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289,
                                        16385, 24577 };
static const uint8_t DIST_EXTRA[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
                                        9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(bitsrc *s, const huff *lit, const huff *dist, uint8_t *out, size_t cap, size_t *len)
{
    for (;;) {
        int sym = decode(s, lit);
        size_t length, back;
        if (s->bad)
            return -1;
        if (sym < 256) {
            if (*len >= cap)
                return -1;
            out[(*len)++] = (uint8_t)sym;
            continue;
        }
        if (sym == 256)
            return 0;
        sym -= 257;
        if (sym >= 29)
            return -1;
        length = LEN_BASE[sym] + take(s, LEN_EXTRA[sym]);
        sym = decode(s, dist);
        if (s->bad || sym >= 30)
            return -1;
        back = DIST_BASE[sym] + take(s, DIST_EXTRA[sym]);
        if (s->bad || back > *len || length > cap - *len)
            return -1;
        for (; length; length--, (*len)++)
            out[*len] = out[*len - back];
    }
}

static int dynamic_tables(bitsrc *s, huff *lit, huff *dist)
{
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    uint8_t len[320];
    huff cl;
    int nlit = (int)take(s, 5) + 257, ndist = (int)take(s, 5) + 1, ncode = (int)take(s, 4) + 4, i = 0;
    if (nlit > 286 || ndist > 30)
        return -1;
    memset(len, 0, sizeof len);
    for (i = 0; i < ncode; i++)
        len[order[i]] = (uint8_t)take(s, 3);
    build(&cl, len, 19);
    for (i = 0; i < nlit + ndist;) {
        int sym = decode(s, &cl), times;
        uint8_t v = 0;
        if (s->bad)
            return -1;
        if (sym < 16) {
            len[i++] = (uint8_t)sym;
            continue;
        }
        if (sym == 16) {
            if (i == 0)
                return -1;
            v = len[i - 1];
            times = 3 + (int)take(s, 2);
        } else {
            times = sym == 17 ? 3 + (int)take(s, 3) : 11 + (int)take(s, 7);
        }
        if (i + times > nlit + ndist)
            return -1;
        while (times--)
            len[i++] = v;
    }
    build(lit, len, nlit);
    build(dist, len + nlit, ndist);
    return 0;
}

/* A zlib stream that must give exactly cap bytes. The Adler checksum is not checked (PNG has its CRCs). */
static int inflate_zlib(const uint8_t *p, size_t n, uint8_t *out, size_t cap)
{
    bitsrc s;
    size_t len = 0;
    unsigned final, type;
    if (n < 2 || (p[0] & 0x0F) != 8 || (p[1] & 0x20))
        return -1;
    memset(&s, 0, sizeof s);
    s.p = p + 2;
    s.n = n - 2;
    do {
        huff lit, dist;
        final = take(&s, 1);
        type = take(&s, 2);
        if (type == 0) {
            size_t blen;
            s.bits = 0;
            s.have = 0;
            if (s.n - s.pos < 4)
                return -1;
            blen = (size_t)s.p[s.pos] | (size_t)s.p[s.pos + 1] << 8;
            s.pos += 4;
            if (blen > s.n - s.pos || blen > cap - len)
                return -1;
            memcpy(out + len, s.p + s.pos, blen);
            s.pos += blen;
            len += blen;
        } else if (type == 1 || type == 2) {
            if (type == 1) {
                uint8_t l[288];
                memset(l, 8, 144);
                memset(l + 144, 9, 112);
                memset(l + 256, 7, 24);
                memset(l + 280, 8, 8);
                build(&lit, l, 288);
                memset(l, 5, 30);
                build(&dist, l, 30);
            } else if (dynamic_tables(&s, &lit, &dist) != 0) {
                return -1;
            }
            if (codes(&s, &lit, &dist, out, cap, &len) != 0)
                return -1;
        } else {
            return -1;
        }
        if (s.bad)
            return -1;
    } while (!final);
    return len == cap ? 0 : -1;
}

/* ------------------------------------------------------------- PNG */

static const uint8_t PNG_MAGIC[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static int unfilter(uint8_t *raw, size_t rowbytes, int rows, size_t bpp)
{
    int y;
    const uint8_t *prev = NULL;
    for (y = 0; y < rows; y++) {
        uint8_t *line = raw + (size_t)y * (rowbytes + 1);
        uint8_t *cur = line + 1;
        size_t x;
        if (line[0] > 4)
            return -1;
        for (x = 0; x < rowbytes; x++) {
            int a = x >= bpp ? cur[x - bpp] : 0;
            int b = prev ? prev[x] : 0;
            int c = prev && x >= bpp ? prev[x - bpp] : 0;
            int add = line[0] == 1 ? a : line[0] == 2 ? b : line[0] == 3 ? (a + b) / 2
                    : line[0] == 4 ? paeth(a, b, c) : 0;
            cur[x] = (uint8_t)(cur[x] + add);
        }
        prev = cur;
    }
    return 0;
}

static unsigned sample(const uint8_t *row, size_t i, int depth)
{
    size_t bit;
    if (depth == 8)
        return row[i];
    if (depth == 16)
        return row[2 * i];
    bit = i * (size_t)depth;
    return (unsigned)(row[bit / 8] >> (8 - depth - (int)(bit % 8))) & ((1u << depth) - 1u);
}

static int png_decode(const uint8_t *d, size_t n, ch_image *img)
{
    size_t pos = 8, rowbytes, bpp, plte_n = 0;
    uint8_t plte[768], *raw;
    uint32_t w = 0, h = 0;
    int depth = 0, type = -1, channels, x, y, rc = -1;
    ch_buf idat;
    memset(plte, 0, sizeof plte);
    ch_buf_init(&idat);
    while (n - pos >= 12) {
        uint32_t len = ch_rd32(d + pos);
        const uint8_t *tag = d + pos + 4, *body = d + pos + 8;
        if (len > n - pos - 12)
            break;
        if (memcmp(tag, "IHDR", 4) == 0 && len == 13) {
            w = ch_rd32(body);
            h = ch_rd32(body + 4);
            depth = body[8];
            type = body[9];
            if (body[10] || body[11] || body[12])
                break;
        } else if (memcmp(tag, "PLTE", 4) == 0 && len <= 768) {
            memcpy(plte, body, len);
            plte_n = len / 3;
        } else if (memcmp(tag, "IDAT", 4) == 0) {
            ch_buf_put(&idat, body, len);
        } else if (memcmp(tag, "IEND", 4) == 0) {
            rc = 0;
            break;
        }
        pos += 12 + (size_t)len;
    }
    channels = type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 1;
    if (rc != 0 || !w || !h || w > MAX_SIDE || h > MAX_SIDE ||
        (type != 0 && type != 2 && type != 3 && type != 4 && type != 6) ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) ||
        (depth < 8 && type != 0 && type != 3) || (depth == 16 && type == 3) || (type == 3 && !plte_n)) {
        ch_buf_free(&idat);
        return -1;
    }
    rowbytes = ((size_t)w * (size_t)channels * (size_t)depth + 7) / 8;
    bpp = ((size_t)channels * (size_t)depth + 7) / 8;
    raw = (uint8_t *)ch_xmalloc((rowbytes + 1) * h);
    if (inflate_zlib(idat.p, idat.len, raw, (rowbytes + 1) * h) != 0 ||
        unfilter(raw, rowbytes, (int)h, bpp) != 0) {
        rc = -1;
    } else {
        img->w = (int)w;
        img->h = (int)h;
        img->rgb = (uint8_t *)ch_xmalloc((size_t)w * h * 3);
        for (y = 0; y < (int)h; y++) {
            const uint8_t *row = raw + (size_t)y * (rowbytes + 1) + 1;
            uint8_t *o = img->rgb + (size_t)y * w * 3;
            for (x = 0; x < (int)w; x++, o += 3) {
                size_t s = (size_t)x * (size_t)channels;
                if (type == 3) {
                    unsigned v = sample(row, s, depth);
                    memcpy(o, plte + 3 * (v & 255u), 3);
                } else if (type == 2 || type == 6) {
                    o[0] = (uint8_t)sample(row, s, depth);
                    o[1] = (uint8_t)sample(row, s + 1, depth);
                    o[2] = (uint8_t)sample(row, s + 2, depth);
                } else {
                    unsigned v = sample(row, s, depth);
                    if (depth < 8)
                        v = v * 255u / ((1u << depth) - 1u);
                    o[0] = o[1] = o[2] = (uint8_t)v;
                }
            }
        }
    }
    free(raw);
    ch_buf_free(&idat);
    return rc;
}

/* ------------------------------------------------------------- BMP */

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* the byte of a 32-bit pixel that a colour mask selects, or -1 */
static int mask_byte(uint32_t mask)
{
    int i;
    for (i = 0; i < 4; i++)
        if (mask == (uint32_t)0xFF << (8 * i))
            return i;
    return -1;
}

static int bmp_decode(const uint8_t *d, size_t n, ch_image *img)
{
    uint32_t off, hsize, comp;
    int32_t w, h;
    int bits, top_down, x, y, order[3] = { 2, 1, 0 };
    size_t stride, step;
    if (n < 54)
        return -1;
    off = le32(d + 10);
    hsize = le32(d + 14);
    w = (int32_t)le32(d + 18);
    h = (int32_t)le32(d + 22);
    bits = d[28] | d[29] << 8;
    comp = le32(d + 30);
    top_down = h < 0;
    if (top_down && h >= -MAX_SIDE)
        h = -h;
    if (hsize < 40 || w <= 0 || h <= 0 || w > MAX_SIDE || h > MAX_SIDE || (bits != 24 && bits != 32) ||
        (comp != 0 && !(comp == 3 && bits == 32)))
        return -1;
    if (comp == 3) {
        if (n < 66)
            return -1;
        for (x = 0; x < 3; x++)
            if ((order[x] = mask_byte(le32(d + 54 + 4 * x))) < 0)
                return -1;
    }
    step = (size_t)bits / 8;
    stride = ((size_t)w * step + 3) & ~(size_t)3;
    if (off > n || stride * (size_t)h > n - off)
        return -1;
    img->w = w;
    img->h = h;
    img->rgb = (uint8_t *)ch_xmalloc((size_t)w * (size_t)h * 3);
    for (y = 0; y < h; y++) {
        const uint8_t *row = d + off + stride * (size_t)(top_down ? y : h - 1 - y);
        uint8_t *o = img->rgb + (size_t)y * (size_t)w * 3;
        for (x = 0; x < w; x++, row += step, o += 3) {
            o[0] = row[order[0]];
            o[1] = row[order[1]];
            o[2] = row[order[2]];
        }
    }
    return 0;
}

/* Binary PPM with 255 levels, "P6 <w> <h> 255" and one byte of space before the pixels: what QEMU's
 * screendump writes. */
static int ppm_decode(const uint8_t *d, size_t n, ch_image *img)
{
    size_t at = 2, size;
    long v[3];
    int i;
    for (i = 0; i < 3; i++) {
        while (at < n && (d[at] == ' ' || d[at] == '\n' || d[at] == '\r' || d[at] == '\t'))
            at++;
        for (v[i] = 0; at < n && d[at] >= '0' && d[at] <= '9' && v[i] < 100000; at++)
            v[i] = v[i] * 10 + (d[at] - '0');
    }
    if (v[0] < 1 || v[0] > 8192 || v[1] < 1 || v[1] > 8192 || v[2] != 255 || at >= n)
        return -1;
    at++;
    size = (size_t)v[0] * (size_t)v[1] * 3;
    if (n - at < size)
        return -1;
    img->w = (int)v[0];
    img->h = (int)v[1];
    img->rgb = (uint8_t *)ch_xmalloc(size);
    memcpy(img->rgb, d + at, size);
    return 0;
}

int ch_image_decode(const uint8_t *data, size_t n, ch_image *img)
{
    memset(img, 0, sizeof *img);
    if (n >= 8 && memcmp(data, PNG_MAGIC, 8) == 0)
        return png_decode(data, n, img);
    if (n >= 2 && data[0] == 'B' && data[1] == 'M')
        return bmp_decode(data, n, img);
    if (n >= 2 && data[0] == 'P' && data[1] == '6')
        return ppm_decode(data, n, img);
    return -1;
}

void ch_image_free(ch_image *img)
{
    free(img->rgb);
    memset(img, 0, sizeof *img);
}

/* ------------------------------------------------------------- PNG writer */

typedef struct {
    ch_buf *out;
    uint32_t bits;
    int have;
} bitsink;

static void put_bits(bitsink *s, unsigned v, int n)
{
    s->bits |= (uint32_t)v << s->have;
    s->have += n;
    while (s->have >= 8) {
        ch_buf_u8(s->out, (uint8_t)s->bits);
        s->bits >>= 8;
        s->have -= 8;
    }
}

/* Huffman codes go most significant bit first */
static void put_code(bitsink *s, unsigned code, int n)
{
    unsigned r = 0;
    int i;
    for (i = 0; i < n; i++)
        r |= ((code >> i) & 1u) << (n - 1 - i);
    put_bits(s, r, n);
}

static void put_symbol(bitsink *s, unsigned v)
{
    if (v < 144)
        put_code(s, 0x30 + v, 8);
    else if (v < 256)
        put_code(s, 0x190 + v - 144, 9);
    else if (v < 280)
        put_code(s, v - 256, 7);
    else
        put_code(s, 0xC0 + v - 280, 8);
}

static void put_match(bitsink *s, size_t len, size_t dist)
{
    int i;
    for (i = 28; LEN_BASE[i] > len; i--) {
    }
    put_symbol(s, 257u + (unsigned)i);
    put_bits(s, (unsigned)(len - LEN_BASE[i]), LEN_EXTRA[i]);
    for (i = 29; DIST_BASE[i] > dist; i--) {
    }
    put_code(s, (unsigned)i, 5);
    put_bits(s, (unsigned)(dist - DIST_BASE[i]), DIST_EXTRA[i]);
}

#define HASH_SIZE 32768u

static void deflate_zlib(const uint8_t *p, size_t n, ch_buf *out)
{
    size_t *head = (size_t *)ch_xmalloc(HASH_SIZE * sizeof *head); /* position + 1 of a 3-byte string */
    uint32_t a = 1, b = 0;
    bitsink s;
    size_t i;
    memset(head, 0, HASH_SIZE * sizeof *head);
    s.out = out;
    s.bits = 0;
    s.have = 0;
    ch_buf_u8(out, 0x78);
    ch_buf_u8(out, 0x01);
    put_bits(&s, 1, 1); /* one final block, fixed code */
    put_bits(&s, 1, 2);
    for (i = 0; i < n;) {
        size_t len = 0, from = 0;
        if (i + 3 <= n) {
            uint32_t h = (((uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8 | p[i + 2]) * 2654435761u) >> 17;
            h %= HASH_SIZE;
            from = head[h];
            head[h] = i + 1;
            if (from && i - (from - 1) <= 32768) {
                from--;
                while (len < 258 && i + len < n && p[from + len] == p[i + len])
                    len++;
            }
        }
        if (len >= 3) {
            put_match(&s, len, i - from);
            i += len;
        } else {
            put_symbol(&s, p[i]);
            i++;
        }
    }
    put_symbol(&s, 256);
    if (s.have)
        put_bits(&s, 0, 8 - s.have);
    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    ch_buf_u32(out, b << 16 | a);
    free(head);
}

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void chunk(ch_buf *out, const char *tag, const uint8_t *body, size_t n)
{
    size_t start;
    ch_buf_u32(out, (uint32_t)n);
    start = out->len;
    ch_buf_put(out, tag, 4);
    if (n)
        ch_buf_put(out, body, n);
    ch_buf_u32(out, crc32_of(out->p + start, n + 4));
}

void ch_png_encode(const ch_image *img, ch_buf *out)
{
    size_t row = (size_t)img->w * 3;
    uint8_t ihdr[13], *raw = (uint8_t *)ch_xmalloc((row + 1) * (size_t)img->h);
    ch_buf z;
    int y;
    for (y = 0; y < img->h; y++) {
        raw[(size_t)y * (row + 1)] = 0; /* no filter */
        memcpy(raw + (size_t)y * (row + 1) + 1, img->rgb + (size_t)y * row, row);
    }
    ch_wr32(ihdr, (uint32_t)img->w);
    ch_wr32(ihdr + 4, (uint32_t)img->h);
    ihdr[8] = 8;
    ihdr[9] = 2;
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    ch_buf_init(&z);
    deflate_zlib(raw, (row + 1) * (size_t)img->h, &z);
    ch_buf_put(out, PNG_MAGIC, 8);
    chunk(out, "IHDR", ihdr, 13);
    chunk(out, "IDAT", z.p, z.len);
    chunk(out, "IEND", NULL, 0);
    ch_buf_free(&z);
    free(raw);
}
