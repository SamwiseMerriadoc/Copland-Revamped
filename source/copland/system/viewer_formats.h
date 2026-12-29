/* ---------------------------------------------------------------------------------------------------
 * viewer_formats.h: what "Viewer" asks of a file before it hands it to QuickDraw or QuickTime: which kind
 * it is, whether its structure holds together, and how large it is shown. Every byte is untrusted: each
 * size is checked against what is there before it is used. Plain C, host-tested
 * (tests/unit/test_viewer_host.c).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_VIEWER_FORMATS_H
#define COPLAND_VIEWER_FORMATS_H

#include <stddef.h>
#include <stdint.h>

#define VW_CC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

enum { kVwOk = 0, kVwDamaged = 1, kVwUnsupported = 2, kVwTooLarge = 3 };
enum { kVwUnknown = 0, kVwText, kVwGif, kVwJpeg, kVwPict, kVwMovie, kVwAiff, kVwWave, kVwAvi };
enum { kVwMaxSide = 8192, kVwMaxDots = 16 * 1024 * 1024 };

static inline uint32_t vw_be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}
static inline uint32_t vw_be32(const uint8_t *p)
{
    return (vw_be16(p) << 16) | vw_be16(p + 2);
}
static inline uint32_t vw_le16(const uint8_t *p)
{
    return ((uint32_t)p[1] << 8) | p[0];
}
static inline uint32_t vw_le32(const uint8_t *p)
{
    return (vw_le16(p + 2) << 16) | vw_le16(p);
}

/* From the file's first bytes where they say what it is, else from its Mac type. */
static inline int vw_kind_of(uint32_t type, const uint8_t *head, size_t n)
{
    if (n >= 6 && vw_be32(head) == VW_CC('G', 'I', 'F', '8') && (head[4] == '7' || head[4] == '9') && head[5] == 'a')
        return kVwGif;
    if (n >= 3 && head[0] == 0xFFu && head[1] == 0xD8u && head[2] == 0xFFu)
        return kVwJpeg;
    if (n >= 12 && vw_be32(head) == VW_CC('R', 'I', 'F', 'F')) {
        if (vw_be32(head + 8) == VW_CC('W', 'A', 'V', 'E'))
            return kVwWave;
        if (vw_be32(head + 8) == VW_CC('A', 'V', 'I', ' '))
            return kVwAvi;
    }
    if (n >= 12 && vw_be32(head) == VW_CC('F', 'O', 'R', 'M') &&
        (vw_be32(head + 8) == VW_CC('A', 'I', 'F', 'F') || vw_be32(head + 8) == VW_CC('A', 'I', 'F', 'C')))
        return kVwAiff;
    switch (type) {
    case VW_CC('T', 'E', 'X', 'T'):
    case VW_CC('t', 't', 'r', 'o'):
        return kVwText;
    case VW_CC('G', 'I', 'F', 'f'):
        return kVwGif;
    case VW_CC('J', 'P', 'E', 'G'):
        return kVwJpeg;
    case VW_CC('P', 'I', 'C', 'T'):
        return kVwPict;
    case VW_CC('M', 'o', 'o', 'V'):
        return kVwMovie;
    case VW_CC('A', 'I', 'F', 'F'):
    case VW_CC('A', 'I', 'F', 'C'):
        return kVwAiff;
    case VW_CC('W', 'A', 'V', 'E'):
        return kVwWave;
    case VW_CC('V', 'f', 'W', ' '):
        return kVwAvi;
    default:
        break;
    }
    if (n >= 8 && (vw_be32(head + 4) == VW_CC('m', 'o', 'o', 'v') || vw_be32(head + 4) == VW_CC('f', 't', 'y', 'p')))
        return kVwMovie;
    return kVwUnknown;
}

/* w x h made to fit maxw x maxh, keeping its shape; never enlarged, never below 1 x 1. Sides up to
 * 32768, so that the products fit 32 bits (the PowerPC program has no 64-bit division). */
static inline void vw_fit(int w, int h, int maxw, int maxh, int *out_w, int *out_h)
{
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (maxw < 1)
        maxw = 1;
    if (maxh < 1)
        maxh = 1;
    if (w > maxw || h > maxh) {
        if (w * maxh >= h * maxw) {
            h = h * maxw / w;
            w = maxw;
        } else {
            w = w * maxh / h;
            h = maxh;
        }
    }
    *out_w = w < 1 ? 1 : w;
    *out_h = h < 1 ? 1 : h;
}

/* A JPEG whole in memory: its segments lead to one baseline or extended frame, a scan and an end mark. */
static inline int vw_jpeg_check(const uint8_t *d, size_t n, int *w, int *h, int *comps)
{
    size_t at = 2, i;
    int seen_frame = 0;
    uint32_t dqt = 0, dht = 0, nc = 0, ids[3] = {0, 0, 0}, tq[3] = {0, 0, 0}; /* the tables seen: a bit each */

    if (n < 4 || d[0] != 0xFFu || d[1] != 0xD8u)
        return kVwDamaged;
    for (;;) {
        uint32_t marker, len;
        if (n - at < 2 || d[at] != 0xFFu)
            return kVwDamaged;
        while (at < n && d[at] == 0xFFu)
            at++;
        if (at >= n)
            return kVwDamaged;
        marker = d[at++];
        if (marker == 0x00u || marker == 0xD8u || marker == 0xD9u || (marker >= 0xD0u && marker <= 0xD7u))
            return kVwDamaged;
        if (n - at < 2)
            return kVwDamaged;
        len = vw_be16(d + at);
        if (len < 2 || len > n - at)
            return kVwDamaged;
        if (marker == 0xC0u || marker == 0xC1u) {
            int height, width, c;
            if (seen_frame || len < 8)
                return kVwDamaged;
            if (d[at + 2] != 8)
                return kVwUnsupported;
            height = (int)vw_be16(d + at + 3);
            width = (int)vw_be16(d + at + 5);
            c = d[at + 7];
            if (width == 0 || height == 0 || len != 8u + 3u * (unsigned)c)
                return kVwDamaged;
            if (c != 1 && c != 3)
                return kVwUnsupported;
            if (width > kVwMaxSide || height > kVwMaxSide || (int32_t)width * height > kVwMaxDots)
                return kVwTooLarge;
            *w = width;
            *h = height;
            *comps = c;
            seen_frame = 1;
            nc = (uint32_t)c;
            {
                uint32_t blocks = 0;
                for (i = 0; i < nc; i++) {
                    const uint8_t *f = d + at + 8 + 3 * i;
                    uint32_t hs = f[1] >> 4, vs = f[1] & 15u;
                    if (hs < 1 || hs > 4 || vs < 1 || vs > 4 || f[2] > 3)
                        return kVwDamaged;
                    blocks += hs * vs;
                    ids[i] = f[0];
                    tq[i] = f[2];
                }
                if (nc > 1 && blocks > 10)
                    return kVwDamaged;
            }
        } else if (marker == 0xDBu) { /* quantization tables */
            for (i = at + 2; i < at + len;) {
                uint32_t wide = d[i] >> 4, id = d[i] & 15u;
                size_t size = wide ? 129u : 65u;
                if (wide > 1 || id > 3 || size > at + len - i)
                    return kVwDamaged;
                dqt |= 1u << id;
                i += size;
            }
        } else if (marker == 0xC4u) { /* Huffman tables: class (DC, AC), number, 16 counts, the values */
            for (i = at + 2; i < at + len;) {
                uint32_t kind = d[i] >> 4, id = d[i] & 15u, values = 0, code = 0, bits;
                if (kind > 1 || id > 3 || at + len - i < 17)
                    return kVwDamaged;
                for (bits = 1; bits <= 16; bits++) {
                    values += d[i + bits];
                    code += d[i + bits];
                    if (code > (1u << bits)) /* more codes than this length has */
                        return kVwDamaged;
                    code <<= 1;
                }
                if (values > 256 || values > at + len - i - 17)
                    return kVwDamaged;
                dht |= 1u << (kind * 4u + id);
                i += 17 + values;
            }
        } else if (marker >= 0xC2u && marker <= 0xCFu && marker != 0xC4u && marker != 0xC8u && marker != 0xCCu) {
            return kVwUnsupported; /* progressive, lossless, arithmetic */
        } else if (marker == 0xDAu) {
            uint32_t ns, s, c;
            if (!seen_frame || len < 3)
                return kVwDamaged;
            ns = d[at + 2];
            if (ns < 1 || ns > nc || len != 6u + 2u * ns)
                return kVwDamaged;
            if (ns != nc)
                return kVwUnsupported; /* one scan for all components only */
            for (s = 0; s < ns; s++) {
                uint32_t id = d[at + 3 + 2 * s], dc = d[at + 4 + 2 * s] >> 4, ac = d[at + 4 + 2 * s] & 15u;
                for (c = 0; c < nc && ids[c] != id; c++) {
                }
                if (c == nc || dc > 3 || ac > 3 || !(dqt & (1u << tq[c])) || !(dht & (1u << dc)) ||
                    !(dht & (1u << (4u + ac))))
                    return kVwDamaged;
            }
            for (i = n - 2; i > at; i--) /* the end mark, after whatever a camera adds */
                if (d[i] == 0xFFu && d[i + 1] == 0xD9u)
                    return kVwOk;
            return kVwDamaged;
        }
        at += len;
    }
}

/* ---- sounds and movies: read in pieces, so that a large file is not loaded ---- */
typedef int (*vw_read_fn)(void *ctx, uint32_t off, void *buf, uint32_t n); /* 0: all n bytes read */

/* Where a WAVE file's samples are. Viewer builds the sound track over them itself: the WAVE importer in
 * D11E4's QuickTime steps 8 bytes short over any other chunk before "data" (EatAIFF fragment, .ParseWave
 * +0x17A0 and +0x1888: offset += size - 8 after the chunk's header was already counted) and leaves the last
 * two bytes of an 18-byte "fmt " unread, so it refuses files that are common on PC disks. */
typedef struct {
    uint32_t data_off, data_len; /* whole frames only */
    uint32_t frames, channels, bits, rate;
} vw_wave;

static inline int vw_wave_parse(vw_read_fn rd, void *ctx, uint32_t size, vw_wave *out)
{
    uint8_t h[26];
    uint32_t at = 12, chunks = 0, align = 0;

    if (size < 12 || rd(ctx, 0, h, 12) || vw_be32(h) != VW_CC('R', 'I', 'F', 'F') ||
        vw_be32(h + 8) != VW_CC('W', 'A', 'V', 'E'))
        return kVwDamaged;
    while (size - at >= 8 && chunks++ < 1000) {
        uint32_t id, len;
        if (rd(ctx, at, h, 8))
            return kVwDamaged;
        id = vw_be32(h);
        len = vw_le32(h + 4);
        at += 8;
        if (len > size - at)
            return kVwDamaged;
        if (id == VW_CC('f', 'm', 't', ' ')) {
            uint32_t tag;
            if (len < 16 || rd(ctx, at, h, 16))
                return kVwDamaged;
            tag = vw_le16(h);
            out->channels = vw_le16(h + 2);
            out->rate = vw_le32(h + 4);
            align = vw_le16(h + 12);
            out->bits = vw_le16(h + 14);
            if (tag == 0xFFFEu && len >= 40) { /* the long form: its sub-format says what it really is */
                if (rd(ctx, at + 24, h + 24, 2))
                    return kVwDamaged;
                tag = vw_le16(h + 24);
            }
            /* the Sound Manager's rate is 16.16: nothing above 65535 Hz */
            if (tag != 1 || out->channels < 1 || out->channels > 2 || (out->bits != 8 && out->bits != 16) ||
                out->rate > 65535u)
                return kVwUnsupported;
            if (out->rate < 1000 || align != out->channels * out->bits / 8)
                return kVwDamaged;
        } else if (id == VW_CC('d', 'a', 't', 'a')) {
            if (!align || len < align)
                return kVwDamaged;
            out->data_off = at;
            out->frames = len / align;
            out->data_len = out->frames * align;
            return kVwOk;
        }
        if (len + (len & 1u) > size - at)
            break;
        at += len + (len & 1u);
    }
    return kVwDamaged;
}

static inline int vw_wave_check(vw_read_fn rd, void *ctx, uint32_t size)
{
    vw_wave w;
    return vw_wave_parse(rd, ctx, size, &w);
}

/* The rate of a COMM chunk, an 80-bit extended number: sign and exponent, then 64 bits of which the first
 * is the units bit. Same limits as WAVE (the Sound Manager's rate is 16.16). */
static inline int vw_aiff_rate(const uint8_t *p)
{
    uint32_t exp = vw_be16(p), high = vw_be32(p + 2), whole;

    if (exp >= 0x7FFFu || !(high & 0x80000000u))
        return kVwDamaged; /* negative, infinite, not a number, zero or not normalized */
    if (exp > 16383u + 15u)
        return kVwUnsupported;
    if (exp < 16383u + 9u)
        return kVwDamaged;
    whole = high >> (31u - (exp - 16383u));
    return whole < 1000 ? kVwDamaged : kVwOk;
}

static inline int vw_aiff_check(vw_read_fn rd, void *ctx, uint32_t size)
{
    uint8_t h[24];
    uint32_t at = 12, chunks = 0, form, data = 0, frames = 0, channels = 0, bits = 0, code = VW_CC('N', 'O', 'N', 'E');
    int comm = 0, ssnd = 0, aifc;
    uint32_t per;

    if (size < 12 || rd(ctx, 0, h, 12) || vw_be32(h) != VW_CC('F', 'O', 'R', 'M'))
        return kVwDamaged;
    form = vw_be32(h + 4);
    aifc = vw_be32(h + 8) == VW_CC('A', 'I', 'F', 'C');
    if ((vw_be32(h + 8) != VW_CC('A', 'I', 'F', 'F') && !aifc) || form > size - 8)
        return kVwDamaged;
    while (size - at >= 8 && chunks++ < 1000) {
        uint32_t id, len;
        if (rd(ctx, at, h, 8))
            return kVwDamaged;
        id = vw_be32(h);
        len = vw_be32(h + 4);
        at += 8;
        if (len > size - at) {
            if (comm && ssnd)
                break;
            return kVwDamaged;
        }
        if (id == VW_CC('C', 'O', 'M', 'M')) {
            int r;
            if (comm || len < (aifc ? 22u : 18u) || rd(ctx, at, h, aifc ? 22u : 18u))
                return kVwDamaged; /* a second one could say something else to the importer */
            channels = vw_be16(h);
            frames = vw_be32(h + 2);
            bits = vw_be16(h + 6);
            if (channels < 1 || channels > 2 || bits < 1 || bits > 32 || frames == 0)
                return kVwDamaged;
            r = vw_aiff_rate(h + 8);
            if (r != kVwOk)
                return r;
            if (aifc)
                code = vw_be32(h + 18);
            comm = 1;
        } else if (id == VW_CC('S', 'S', 'N', 'D')) {
            uint32_t offset;
            if (ssnd || len < 8 || rd(ctx, at, h, 8))
                return kVwDamaged;
            offset = vw_be32(h);
            if (offset > len - 8)
                return kVwDamaged;
            data = len - 8 - offset;
            ssnd = 1;
        }
        if (len + (len & 1u) > size - at)
            break;
        at += len + (len & 1u);
    }
    if (!comm || !ssnd)
        return kVwDamaged;
    /* the least bytes one counted frame can take: for the compressed kinds a "frame" is a packet */
    if (code == VW_CC('N', 'O', 'N', 'E') || code == VW_CC('t', 'w', 'o', 's') || code == VW_CC('s', 'o', 'w', 't') ||
        code == VW_CC('r', 'a', 'w', ' '))
        per = (bits + 7u) / 8u * channels;
    else if (code == VW_CC('i', 'm', 'a', '4'))
        per = 34u * channels;
    else if (code == VW_CC('u', 'l', 'a', 'w') || code == VW_CC('U', 'L', 'A', 'W') ||
             code == VW_CC('a', 'l', 'a', 'w') || code == VW_CC('A', 'L', 'A', 'W'))
        per = channels;
    else if (code == VW_CC('M', 'A', 'C', '3') || code == VW_CC('M', 'A', 'C', '6'))
        per = 0; /* counted in packets by some writers, in samples by others: one byte for six at the least */
    else
        return kVwUnsupported;
    if (per ? frames > data / per : frames / 6u > data / channels)
        return kVwDamaged;
    return kVwOk;
}

/* A movie's data fork: its atoms fit inside it, and there is a 'moov' here or in the resource fork. */
static inline int vw_movie_check(vw_read_fn rd, void *ctx, uint32_t size, int has_rsrc)
{
    uint8_t h[8];
    uint32_t at = 0, atoms = 0;
    int moov = 0;

    while (size - at >= 8 && atoms++ < 1000) {
        uint32_t len;
        if (rd(ctx, at, h, 8))
            return kVwDamaged;
        len = vw_be32(h);
        if (vw_be32(h + 4) == VW_CC('m', 'o', 'o', 'v'))
            moov = 1;
        if (len == 0)
            len = size - at;
        if (len < 8 || len > size - at)
            return has_rsrc ? kVwOk : kVwDamaged; /* a Mac movie's data fork may be only samples */
        at += len;
    }
    return moov || has_rsrc ? kVwOk : kVwDamaged;
}

#include "viewer_pict.h"

#endif /* COPLAND_VIEWER_FORMATS_H */
