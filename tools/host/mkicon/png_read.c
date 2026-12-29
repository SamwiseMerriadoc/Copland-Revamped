/*
 * png_read.c — see png_read.h. The inflate is a compact canonical-Huffman decoder after RFC 1951; the
 * checks are those of RFC 1950 (header, Adler-32) and the PNG specification (signature, chunk CRC-32,
 * filters 0 to 4).
 */
#include "png_read.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kMaxBits = 15, kMaxLit = 288, kMaxDist = 30, kMaxFile = 1 << 20 };

typedef struct {
    const uint8_t *in;
    size_t len, at;
    uint32_t bits;
    int nbits;
    uint8_t *out;
    size_t cap, n;
    const char *why;
} inflate_state;

typedef struct {
    uint16_t count[kMaxBits + 1];
    uint16_t symbol[kMaxLit];
} huffman;

static int fail(inflate_state *s, const char *why)
{
    if (s->why == NULL)
        s->why = why;
    return -1;
}

static int getbits(inflate_state *s, int need, uint32_t *v)
{
    uint32_t val = s->bits;
    while (s->nbits < need) {
        if (s->at >= s->len)
            return fail(s, "the compressed data ends too soon");
        val |= (uint32_t)s->in[s->at++] << s->nbits;
        s->nbits += 8;
    }
    s->bits = val >> need;
    s->nbits -= need;
    *v = val & ((1u << need) - 1u);
    return 0;
}

/* Builds the decoding tables from the code lengths; 0 for a complete or incomplete code, -1 if over-subscribed. */
static int construct(huffman *h, const uint8_t *length, int n)
{
    uint16_t offs[kMaxBits + 1];
    int sym, len, left = 1;

    for (len = 0; len <= kMaxBits; len++)
        h->count[len] = 0;
    for (sym = 0; sym < n; sym++)
        h->count[length[sym]]++;
    if (h->count[0] == n)
        return 0;
    for (len = 1; len <= kMaxBits; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0)
            return -1;
    }
    offs[1] = 0;
    for (len = 1; len < kMaxBits; len++)
        offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
    for (sym = 0; sym < n; sym++)
        if (length[sym] != 0)
            h->symbol[offs[length[sym]]++] = (uint16_t)sym;
    return 0;
}

static int decode(inflate_state *s, const huffman *h)
{
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len <= kMaxBits; len++) {
        uint32_t b;
        int count;
        if (getbits(s, 1, &b) != 0)
            return -1;
        code |= (int)b;
        count = h->count[len];
        if (code - count < first)
            return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return fail(s, "an invalid Huffman code");
}

static int emit(inflate_state *s, uint8_t b)
{
    if (s->n >= s->cap)
        return fail(s, "more data than the picture can hold");
    s->out[s->n++] = b;
    return 0;
}

static int codes(inflate_state *s, const huffman *lit, const huffman *dist)
{
    static const uint16_t lbase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t dbase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
                                       33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
                                       1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        int sym = decode(s, lit);
        if (sym < 0)
            return -1;
        if (sym < 256) {
            if (emit(s, (uint8_t)sym) != 0)
                return -1;
        } else if (sym == 256) {
            return 0;
        } else {
            uint32_t extra, d;
            size_t length, distance;
            int ds;
            sym -= 257;
            if (sym >= 29)
                return fail(s, "an invalid length code");
            if (getbits(s, lext[sym], &extra) != 0)
                return -1;
            length = (size_t)lbase[sym] + extra;
            ds = decode(s, dist);
            if (ds < 0)
                return -1;
            if (ds >= kMaxDist)
                return fail(s, "an invalid distance code");
            if (getbits(s, dext[ds], &d) != 0)
                return -1;
            distance = (size_t)dbase[ds] + d;
            if (distance > s->n)
                return fail(s, "a distance that reaches before the start");
            if (length > s->cap - s->n)
                return fail(s, "more data than the picture can hold");
            while (length-- > 0) {
                s->out[s->n] = s->out[s->n - distance];
                s->n++;
            }
        }
    }
}

static int dynamic_block(inflate_state *s)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t lengths[kMaxLit + kMaxDist];
    huffman lit, dist, lencode;
    uint32_t nlen, ndist, ncode, v;
    uint32_t idx;

    if (getbits(s, 5, &nlen) || getbits(s, 5, &ndist) || getbits(s, 4, &ncode))
        return -1;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > kMaxDist)
        return fail(s, "too many length or distance codes");
    memset(lengths, 0, sizeof lengths);
    for (idx = 0; idx < ncode; idx++) {
        if (getbits(s, 3, &v))
            return -1;
        lengths[order[idx]] = (uint8_t)v;
    }
    if (construct(&lencode, lengths, 19) != 0)
        return fail(s, "an over-subscribed code length code");
    memset(lengths, 0, sizeof lengths);
    for (idx = 0; idx < nlen + ndist;) {
        int sym = decode(s, &lencode);
        if (sym < 0)
            return -1;
        if (sym < 16) {
            lengths[idx++] = (uint8_t)sym;
        } else {
            uint32_t rep, extra;
            uint8_t prev = 0;
            if (sym == 16) {
                if (idx == 0)
                    return fail(s, "a repeat with nothing before it");
                prev = lengths[idx - 1];
                if (getbits(s, 2, &extra))
                    return -1;
                rep = 3 + extra;
            } else if (sym == 17) {
                if (getbits(s, 3, &extra))
                    return -1;
                rep = 3 + extra;
            } else {
                if (getbits(s, 7, &extra))
                    return -1;
                rep = 11 + extra;
            }
            if (idx + rep > nlen + ndist)
                return fail(s, "a repeat past the last code length");
            while (rep-- > 0)
                lengths[idx++] = prev;
        }
    }
    if (lengths[256] == 0)
        return fail(s, "no end-of-block code");
    if (construct(&lit, lengths, (int)nlen) != 0)
        return fail(s, "an over-subscribed literal code");
    if (construct(&dist, lengths + nlen, (int)ndist) != 0)
        return fail(s, "an over-subscribed distance code");
    return codes(s, &lit, &dist);
}

static uint32_t adler32(const uint8_t *p, size_t n)
{
    uint32_t a = 1, b = 0;
    size_t i;
    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

int png_zlib_inflate(const uint8_t *data, size_t len, uint8_t *out, size_t cap, size_t *n, char *err, size_t errlen)
{
    inflate_state s;
    huffman lit, dist;
    uint8_t lengths[kMaxLit];
    uint32_t last, type, v;
    int i;

    memset(&s, 0, sizeof s);
    s.in = data;
    s.len = len;
    s.out = out;
    s.cap = cap;
    if (len < 2 + 4) {
        snprintf(err, errlen, "the zlib stream is too short");
        return -1;
    }
    if ((data[0] & 0x0F) != 8 || (data[0] >> 4) > 7 || ((data[0] << 8) | data[1]) % 31 != 0 || (data[1] & 0x20)) {
        snprintf(err, errlen, "not a zlib stream (header %02x %02x)", data[0], data[1]);
        return -1;
    }
    s.at = 2;
    do {
        if (getbits(&s, 1, &last) || getbits(&s, 2, &type))
            goto bad;
        if (type == 0) {
            uint32_t n1, n2;
            s.bits = 0;
            s.nbits = 0;
            if (s.at + 4 > s.len) {
                fail(&s, "the compressed data ends too soon");
                goto bad;
            }
            n1 = (uint32_t)s.in[s.at] | ((uint32_t)s.in[s.at + 1] << 8);
            n2 = (uint32_t)s.in[s.at + 2] | ((uint32_t)s.in[s.at + 3] << 8);
            s.at += 4;
            if ((n1 ^ 0xFFFFu) != n2) {
                fail(&s, "a stored block with a wrong length check");
                goto bad;
            }
            if (n1 > s.len - s.at) {
                fail(&s, "the compressed data ends too soon");
                goto bad;
            }
            if (n1 > s.cap - s.n) {
                fail(&s, "more data than the picture can hold");
                goto bad;
            }
            memcpy(s.out + s.n, s.in + s.at, n1);
            s.n += n1;
            s.at += n1;
        } else if (type == 1) {
            for (i = 0; i < 144; i++)
                lengths[i] = 8;
            for (; i < 256; i++)
                lengths[i] = 9;
            for (; i < 280; i++)
                lengths[i] = 7;
            for (; i < kMaxLit; i++)
                lengths[i] = 8;
            construct(&lit, lengths, kMaxLit);
            for (i = 0; i < kMaxDist; i++)
                lengths[i] = 5;
            construct(&dist, lengths, kMaxDist);
            if (codes(&s, &lit, &dist) != 0)
                goto bad;
        } else if (type == 2) {
            if (dynamic_block(&s) != 0)
                goto bad;
        } else {
            fail(&s, "a block of the reserved type 3");
            goto bad;
        }
    } while (!last);
    /* the Adler-32 follows on a byte boundary */
    if (s.at + 4 > s.len) {
        fail(&s, "the Adler-32 is missing");
        goto bad;
    }
    v = ((uint32_t)s.in[s.at] << 24) | ((uint32_t)s.in[s.at + 1] << 16) | ((uint32_t)s.in[s.at + 2] << 8) |
        s.in[s.at + 3];
    if (v != adler32(out, s.n)) {
        fail(&s, "the Adler-32 does not match");
        goto bad;
    }
    if (s.at + 4 != s.len) {
        fail(&s, "data after the Adler-32");
        goto bad;
    }
    *n = s.n;
    return 0;
bad:
    snprintf(err, errlen, "%s", s.why ? s.why : "a damaged zlib stream");
    return -1;
}

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    static uint32_t table[256];
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    if (table[1] == 0) {
        uint32_t k, j;
        for (k = 0; k < 256; k++) {
            uint32_t x = k;
            for (j = 0; j < 8; j++)
                x = (x & 1) ? 0xEDB88320u ^ (x >> 1) : x >> 1;
            table[k] = x;
        }
    }
    for (i = 0; i < n; i++)
        c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int refuse(char *err, size_t errlen, const char *msg)
{
    snprintf(err, errlen, "%s", msg);
    return -1;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

int png_read_32(const uint8_t *data, size_t len, uint8_t rgba[kPngPixels * 4], char *err, size_t errlen)
{
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    static uint8_t zdata[kMaxFile];
    static uint8_t raw[kPngSide * (1 + kPngSide * 4)];
    char inner[128], msg[192];
    size_t at = 8, zlen = 0, want, n = 0, bpp = 0, stride, y, x, k;
    int seen_ihdr = 0, seen_idat = 0, seen_iend = 0, ctype = 0, after_idat = 0;

    if (len > kMaxFile)
        return refuse(err, errlen, "the file is larger than 1 MiB");
    if (len < 8 || memcmp(data, sig, 8) != 0)
        return refuse(err, errlen, "not a PNG file (bad signature)");
    while (!seen_iend) {
        uint32_t clen;
        const uint8_t *type;
        if (at + 12 > len)
            return refuse(err, errlen, "the PNG is truncated (a chunk is cut off)");
        clen = be32(data + at);
        type = data + at + 4;
        if (clen > 0x7FFFFFFFu || (size_t)clen > len - at - 12)
            return refuse(err, errlen, "a chunk is longer than the file (oversized chunk)");
        if (be32(data + at + 8 + clen) != crc32_of(type, (size_t)clen + 4)) {
            snprintf(msg, sizeof msg, "bad CRC in chunk %.4s", (const char *)type);
            return refuse(err, errlen, msg);
        }
        if (!seen_ihdr) {
            const uint8_t *h = data + at + 8;
            if (memcmp(type, "IHDR", 4) != 0 || clen != 13)
                return refuse(err, errlen, "the first chunk is not a 13-byte IHDR");
            if (be32(h) != kPngSide || be32(h + 4) != kPngSide)
                return refuse(err, errlen, "the picture must be 32 x 32");
            if (h[8] != 8)
                return refuse(err, errlen, "the picture must have 8 bits per channel (not 16, not less)");
            ctype = h[9];
            if (ctype == 3)
                return refuse(err, errlen, "a palette picture (colour type 3) is not accepted: save it as RGB");
            if (ctype != 2 && ctype != 6)
                return refuse(err, errlen, "the colour type must be 2 (RGB) or 6 (RGBA)");
            if (h[10] != 0 || h[11] != 0)
                return refuse(err, errlen, "unknown compression or filter method");
            if (h[12] != 0)
                return refuse(err, errlen, "an interlaced picture is not accepted");
            bpp = ctype == 2 ? 3 : 4;
            seen_ihdr = 1;
        } else if (memcmp(type, "IDAT", 4) == 0) {
            if (after_idat)
                return refuse(err, errlen, "the IDAT chunks are not in a row");
            if ((size_t)clen > kMaxFile - zlen)
                return refuse(err, errlen, "too much picture data");
            memcpy(zdata + zlen, data + at + 8, clen);
            zlen += clen;
            seen_idat = 1;
        } else if (memcmp(type, "IEND", 4) == 0) {
            if (clen != 0)
                return refuse(err, errlen, "IEND is not empty");
            seen_iend = 1;
        } else {
            if (seen_idat)
                after_idat = 1;
            if (!(type[0] & 0x20)) { /* a critical chunk this reader does not know */
                snprintf(msg, sizeof msg, "an unknown critical chunk %.4s", (const char *)type);
                return refuse(err, errlen, msg);
            }
        }
        at += 12 + (size_t)clen;
    }
    if (!seen_idat)
        return refuse(err, errlen, "the PNG has no IDAT chunk");
    stride = 1 + kPngSide * bpp;
    want = kPngSide * stride;
    if (png_zlib_inflate(zdata, zlen, raw, want, &n, inner, sizeof inner) != 0) {
        snprintf(msg, sizeof msg, "the picture data is damaged: %s", inner);
        return refuse(err, errlen, msg);
    }
    if (n != want)
        return refuse(err, errlen, "the picture data is shorter than 32 rows");
    /* the filters, in place */
    for (y = 0; y < kPngSide; y++) {
        uint8_t *row = raw + y * stride + 1;
        const uint8_t *up = y ? raw + (y - 1) * stride + 1 : NULL;
        int f = raw[y * stride];
        if (f > 4)
            return refuse(err, errlen, "an unknown row filter");
        for (x = 0; x < kPngSide * bpp; x++) {
            int a = x >= bpp ? row[x - bpp] : 0, b = up ? up[x] : 0, c = (up && x >= bpp) ? up[x - bpp] : 0, add = 0;
            switch (f) {
            case 1: add = a; break;
            case 2: add = b; break;
            case 3: add = (a + b) / 2; break;
            case 4: add = paeth(a, b, c); break;
            default: break;
            }
            row[x] = (uint8_t)(row[x] + add);
        }
    }
    for (y = 0; y < kPngSide; y++)
        for (x = 0; x < kPngSide; x++) {
            const uint8_t *s = raw + y * stride + 1 + x * bpp;
            uint8_t *d = rgba + 4 * (y * kPngSide + x);
            for (k = 0; k < 3; k++)
                d[k] = s[k];
            d[3] = bpp == 4 ? s[3] : 255;
        }
    return 0;
}
