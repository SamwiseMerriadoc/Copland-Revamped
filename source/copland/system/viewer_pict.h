/* ---------------------------------------------------------------------------------------------------
 * viewer_pict.h: a walk through a QuickDraw picture before DrawPicture sees it (Inside Macintosh: Imaging
 * With QuickDraw, appendix A). DrawPicture trusts its data: a cut-off or forged picture can read past the
 * block or unpack past a row. Every opcode's length, every pixel map and every packed row is checked, up
 * to the end opcode. The lengths are the ones D11E4's own Quickdraw fragment reads (PicItem, PicItemBits,
 * GetPicOp, _eGetPixMapData, _eStdOpcode), which are not everywhere those of the book. Plain C, host-tested.
 * Part of viewer_formats.h.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_VIEWER_PICT_H
#define COPLAND_VIEWER_PICT_H

typedef struct {
    const uint8_t *d;
    size_t n, at;
    int bad; /* 0, or the kVw result that refuses the picture */
} VwWalk;

static inline const uint8_t *vw_take(VwWalk *k, size_t len)
{
    const uint8_t *p = k->d + k->at;
    if (k->bad || len > k->n - k->at) {
        k->bad = 1;
        return 0;
    }
    k->at += len;
    return p;
}
static inline void vw_skip(VwWalk *k, size_t len)
{
    (void)vw_take(k, len);
}
static inline uint32_t vw_w8(VwWalk *k)
{
    const uint8_t *p = vw_take(k, 1);
    return p ? p[0] : 0;
}
static inline uint32_t vw_w16(VwWalk *k)
{
    const uint8_t *p = vw_take(k, 2);
    return p ? vw_be16(p) : 0;
}
static inline uint32_t vw_w32(VwWalk *k)
{
    const uint8_t *p = vw_take(k, 4);
    return p ? vw_be32(p) : 0;
}

/* A region: bounds, then for each y the x's where it turns on and off (in pairs) and an end mark, then a
 * last end mark. QuickDraw follows the marks, not the size. */
static inline void vw_region(VwWalk *k)
{
    uint32_t size = vw_w16(k);
    const uint8_t *p;
    size_t words, at = 0, turns;

    if (size < 10 || size > 0x7FFFu || (size & 1u)) {
        k->bad = 1;
        return;
    }
    p = vw_take(k, size - 2);
    if (!p || size == 10)
        return;
    p += 8;
    words = (size - 10) / 2;
    while (at < words) {
        if (vw_be16(p + 2 * at++) == 0x7FFFu) {
            if (at != words)
                k->bad = 1;
            return;
        }
        for (turns = 0; at < words && vw_be16(p + 2 * at) != 0x7FFFu; at++)
            turns++;
        if (at >= words || (turns & 1u))
            break;
        at++;
    }
    k->bad = 1;
}

/* A polygon: its size, bounds and whole points. */
static inline void vw_polygon(VwWalk *k)
{
    uint32_t size = vw_w16(k);
    if (size < 10 || size > 0x7FFFu || (size - 10) % 4u)
        k->bad = 1;
    else
        vw_skip(k, size - 2);
}

/* One packed row of `count` bytes as D11E4 unpacks it: exactly `room` bytes. A count byte of 0x80 is a run
 * of 129 to D11E4, not "nothing". unit: 1 bytes, 2 words. */
static inline int vw_row_fits(const uint8_t *s, size_t count, size_t room, size_t unit)
{
    size_t i = 0, out = 0;
    while (i < count) {
        uint32_t c = s[i++];
        size_t run;
        if (c < 128u) {
            run = (size_t)(c + 1u) * unit;
            if (run > count - i)
                return 0;
            i += run;
        } else {
            run = (size_t)(257u - c) * unit;
            if (unit > count - i)
                return 0;
            i += unit;
        }
        out += run;
        if (out > room)
            return 0;
    }
    return out == room;
}

typedef struct {
    uint32_t row_bytes, pack_type, pixel_type, pixel_size, cmp_count;
    int width, height;
} VwPix;

/* rowBytes (already read) and what follows it of a bitmap or pixel map. */
static inline void vw_pixmap(VwWalk *k, uint32_t row_word, VwPix *m)
{
    int top, left, bottom, right;

    m->row_bytes = row_word & 0x7FFFu;
    if (row_word & 0x4000u)
        k->bad = 1;
    top = (int16_t)vw_w16(k);
    left = (int16_t)vw_w16(k);
    bottom = (int16_t)vw_w16(k);
    right = (int16_t)vw_w16(k);
    m->width = right - left;
    m->height = bottom - top;
    m->pack_type = 0;
    m->pixel_type = 0;
    m->pixel_size = 1;
    m->cmp_count = 1;
    if (row_word & 0x8000u) {
        vw_skip(k, 2); /* version */
        m->pack_type = vw_w16(k);
        vw_skip(k, 4 + 4 + 4); /* packSize, resolutions */
        m->pixel_type = vw_w16(k);
        m->pixel_size = vw_w16(k);
        m->cmp_count = vw_w16(k);
        vw_skip(k, 2 + 4 + 4 + 4); /* cmpSize, planeBytes, table, reserved */
    }
    if (m->width <= 0 || m->height <= 0 || m->width > kVwMaxSide || m->height > kVwMaxSide)
        k->bad = 1;
    if (m->pixel_size != 1 && m->pixel_size != 2 && m->pixel_size != 4 && m->pixel_size != 8 &&
        m->pixel_size != 16 && m->pixel_size != 32)
        k->bad = 1;
    else if (!k->bad && (size_t)m->row_bytes * 8u < (size_t)m->width * m->pixel_size)
        k->bad = 1;
}

static inline void vw_color_table(VwWalk *k)
{
    uint32_t size;
    vw_skip(k, 4 + 2);
    size = vw_w16(k);
    if (size > 255u)
        k->bad = 1;
    else
        vw_skip(k, (size_t)(size + 1u) * 8u);
}

/* The dots of a pixel map. D11E4 chooses how they are stored by rowBytes, then the pixel type (0: indexed,
 * and every plain bitmap), then the pack type; the opcode (0x90 or 0x98) has no say. */
static inline void vw_pixels(VwWalk *k, const VwPix *m)
{
    uint32_t type;
    size_t unit = 1, room = m->row_bytes, longest;
    int y;

    if (k->bad)
        return;
    type = m->row_bytes < 8 ? 1u : m->pixel_type == 0 ? 0u : m->pack_type;
    if (type == 1) {
        vw_skip(k, (size_t)m->row_bytes * (size_t)m->height);
        return;
    }
    if (type == 2) { /* 32 bits without the unused byte */
        if (m->pixel_size != 32 || (m->row_bytes & 3u))
            k->bad = 1;
        else
            vw_skip(k, (size_t)(m->row_bytes / 4u) * 3u * (size_t)m->height);
        return;
    }
    if (type == 3) {
        if (m->pixel_size != 16 || (m->row_bytes & 1u))
            k->bad = 1;
        unit = 2;
    } else if (type == 4) {
        if (m->pixel_size != 32 || (m->cmp_count != 3 && m->cmp_count != 4) || (m->row_bytes & 3u))
            k->bad = 1;
        else if (m->cmp_count == 3)
            room = m->row_bytes - m->row_bytes / 4u;
    } else if (type != 0) {
        k->bad = 1; /* D11E4 passes such rows over and paints nothing */
    }
    longest = room + (room + 127u) / 128u; /* D11E4's buffer for a packed row */
    for (y = 0; y < m->height && !k->bad; y++) {
        size_t count = m->row_bytes > 250 ? vw_w16(k) : vw_w8(k);
        const uint8_t *row = vw_take(k, count);
        if (row && (count > longest || !vw_row_fits(row, count, room, unit)))
            k->bad = 1;
    }
}

/* D11E4 reads a color table after a pixel map of 8 bits or fewer (in a pattern: after any). */
static inline int vw_has_table(uint32_t row_word, const VwPix *m)
{
    return (row_word & 0x8000u) && m->pixel_size <= 8;
}

static inline void vw_pix_pattern(VwWalk *k)
{
    uint32_t type = vw_w16(k);
    vw_skip(k, 8); /* the old pattern */
    if (type == 2) {
        vw_skip(k, 6);
    } else if (type == 1) {
        VwPix m;
        uint32_t row = vw_w16(k);
        if (!(row & 0x8000u)) {
            k->bad = 1;
            return;
        }
        vw_pixmap(k, row, &m);
        vw_color_table(k);
        vw_pixels(k, &m);
    } else {
        k->bad = 1;
    }
}

static inline void vw_bits_op(VwWalk *k, uint32_t op)
{
    VwPix m;
    uint32_t row;

    if (op == 0x9Au || op == 0x9Bu)
        vw_skip(k, 4); /* baseAddr */
    row = vw_w16(k);
    if ((op == 0x9Au || op == 0x9Bu) && !(row & 0x8000u))
        k->bad = 1;
    vw_pixmap(k, row, &m);
    if (vw_has_table(row, &m))
        vw_color_table(k);
    vw_skip(k, 8 + 8 + 2); /* source, destination, mode */
    if (op & 1u)
        vw_region(k); /* the mask region */
    vw_pixels(k, &m);
}

/* An ImageDescription and `data` bytes of its picture (0 data: the size the description gives). The caps
 * are those of a JPEG file. */
static inline void vw_image(VwWalk *k, uint32_t data)
{
    const uint8_t *d, *bits;
    uint32_t size, codec, w, h, depth;

    if (k->bad || k->n - k->at < 86) {
        k->bad = 1;
        return;
    }
    size = vw_be32(k->d + k->at);
    d = size >= 86 ? vw_take(k, size) : 0;
    if (!d) {
        k->bad = 1;
        return;
    }
    codec = vw_be32(d + 4);
    w = vw_be16(d + 32);
    h = vw_be16(d + 34);
    depth = vw_be16(d + 82);
    if (!data)
        data = vw_be32(d + 44);
    bits = vw_take(k, data);
    if (!bits)
        return;
    if (!w || !h || !data ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16 && depth != 24 && depth != 32 &&
         depth != 33 && depth != 34 && depth != 36 && depth != 40)) {
        k->bad = 1;
    } else if (w > kVwMaxSide || h > kVwMaxSide || w * h > (uint32_t)kVwMaxDots) {
        k->bad = kVwTooLarge;
    } else if (codec == VW_CC('j', 'p', 'e', 'g')) {
        int jw, jh, comps, r = vw_jpeg_check(bits, data, &jw, &jh, &comps);
        if (r != kVwOk)
            k->bad = r;
        else if ((uint32_t)jw > w || (uint32_t)jh > h)
            k->bad = 1;
    } else if (codec == VW_CC('r', 'a', 'w', ' ')) {
        if (data < (w * (depth > 32 ? depth - 32 : depth) + 7u) / 8u * h)
            k->bad = 1;
    }
}

/* Opcode 0x8200, a picture that QuickTime compressed (Inside Macintosh: QuickTime, "The compressed picture
 * data format"): everything must lie inside the opcode's length. */
static inline void vw_quicktime(VwWalk *k)
{
    uint32_t len = vw_w32(k), matte, mask;
    const uint8_t *p = vw_take(k, len);
    VwWalk q;

    if (!p)
        return;
    q.d = p;
    q.n = len;
    q.at = 0;
    q.bad = 0;
    vw_skip(&q, 2 + 36); /* version, matrix */
    matte = vw_w32(&q);
    vw_skip(&q, 8 + 2 + 8 + 4); /* matte rectangle, mode, source, accuracy */
    mask = vw_w32(&q);
    if (matte)
        vw_image(&q, matte);
    if (mask) {
        size_t from = q.at;
        vw_region(&q);
        if (q.at - from != mask)
            q.bad = 1;
    }
    vw_image(&q, 0);
    if (q.bad)
        k->bad = q.bad;
    else if (q.n - q.at > 1) /* a byte of padding at most */
        k->bad = 1;
}

/* The data of one opcode. v2: version 2 (two-byte opcodes, word aligned). */
static inline void vw_opcode(VwWalk *k, uint32_t op)
{
    /* bytes after opcodes 0x00..0x23; 0xFF: looked at below */
    static const uint8_t kFixed[0x24] = {0,    0xFF, 8,    2,    1,    2, 4,    4, 2, 8, 8, 4,
                                         4,    2,    4,    4,    8,    1, 0xFF, 0xFF, 0xFF, 2, 2, 0,
                                         0,    0,    6,    6,    0,    6, 0,    6, 8, 4, 6, 2};
    if (op == 0x01u || (op >= 0x80u && op <= 0x87u)) {
        vw_region(k);
    } else if (op >= 0x70u && op <= 0x77u) {
        vw_polygon(k);
    } else if (op == 0x11u) {
        k->bad = 1; /* a second version opcode would change how D11E4 reads all that follows */
    } else if (op >= 0x12u && op <= 0x14u) {
        vw_pix_pattern(k);
    } else if (op < 0x24u) {
        vw_skip(k, kFixed[op]);
    } else if (op == 0x2Cu) { /* a font's number and name: D11E4 holds them in 256 bytes of stack */
        uint32_t len = vw_w16(k);
        const uint8_t *p = len >= 3 && len <= 257 ? vw_take(k, len) : 0;
        if (!p || p[2] > len - 3)
            k->bad = 1;
    } else if (op == 0x2Eu) { /* glyph state: D11E4 reads four bytes whatever the length says */
        uint32_t len = vw_w16(k);
        if (len < 4 || len > 0x7FFFu)
            k->bad = 1;
        else
            vw_skip(k, len);
    } else if ((op >= 0x24u && op <= 0x27u) || op == 0x2Du || op == 0x2Fu) { /* a signed length */
        uint32_t len = vw_w16(k);
        if (len > 0x7FFFu)
            k->bad = 1;
        else
            vw_skip(k, len);
    } else if (op <= 0x2Bu) { /* text: where, a count, the characters */
        vw_skip(k, op == 0x28u ? 4u : op == 0x2Bu ? 2u : 1u);
        vw_skip(k, vw_w8(k));
    } else if (op < 0x70u) { /* rect, round rect, oval, arc: in groups of 16, the upper 8 reuse the last one */
        int same = (op & 0x0Fu) >= 8u;
        if (op >= 0x60u)
            vw_skip(k, same ? 4u : 12u);
        else
            vw_skip(k, same ? 0u : 8u);
    } else if (op < 0x90u) {
        /* the "same polygon / region" opcodes: nothing */
    } else if (op == 0x90u || op == 0x91u || (op >= 0x98u && op <= 0x9Bu)) {
        vw_bits_op(k, op);
    } else if (op <= 0x9Fu) {
        vw_skip(k, vw_w16(k));
    } else if (op == 0xA0u) {
        vw_skip(k, 2);
    } else if (op == 0xA1u) {
        vw_skip(k, 2);
        vw_skip(k, vw_w16(k));
    } else if (op <= 0xAFu) {
        vw_skip(k, vw_w16(k));
    } else if (op <= 0xCFu) {
        /* nothing */
    } else if (op <= 0xDFu) {
        vw_skip(k, vw_w16(k));
    } else if (op <= 0xFEu) {
        vw_skip(k, vw_w32(k));
    } else if (op < 0x8000u) {
        vw_skip(k, (size_t)(op >> 8) * 2u);
    } else if (op < 0x8100u) {
        /* nothing */
    } else if (op == 0x8200u) {
        vw_quicktime(k);
    } else if (op == 0x8201u || op == 0x8202u) {
        k->bad = kVwUnsupported; /* QuickTime reads these too, in a way not checked here */
    } else {
        vw_skip(k, vw_w32(k));
    }
}

/* A picture at d (a file's 512-byte header already left out). frame: top, left, bottom, right. */
static inline int vw_pict_at(const uint8_t *d, size_t n, int frame[4])
{
    VwWalk k;
    int v2 = 0, i;
    size_t ops = 0;

    k.d = d;
    k.n = n;
    k.at = 0;
    k.bad = 0;
    vw_skip(&k, 2);
    for (i = 0; i < 4; i++)
        frame[i] = (int16_t)vw_w16(&k);
    if (k.bad || frame[2] <= frame[0] || frame[3] <= frame[1])
        return kVwDamaged;
    if (frame[2] - frame[0] > kVwMaxSide || frame[3] - frame[1] > kVwMaxSide)
        return kVwTooLarge;
    if (n - k.at >= 4 && vw_be32(d + k.at) == 0x001102FFu) {
        v2 = 1;
        k.at += 4;
    } else if (n - k.at >= 2 && vw_be16(d + k.at) == 0x1101u) {
        k.at += 2;
    } else {
        return kVwDamaged;
    }
    while (!k.bad && ops++ < 2000000u) {
        uint32_t op;
        if (v2 && (k.at & 1u))
            vw_skip(&k, 1);
        op = v2 ? vw_w16(&k) : vw_w8(&k);
        if (k.bad)
            break;
        if (op == 0xFFu)
            return kVwOk;
        vw_opcode(&k, op);
    }
    return k.bad ? k.bad : kVwDamaged;
}

/* A PICT file: 512 bytes of header, then the picture (some programs leave the header out). *start: where the
 * picture begins. */
static inline int vw_pict_check(const uint8_t *d, size_t n, size_t *start, int frame[4])
{
    int r = kVwDamaged;
    if (n > 512) {
        r = vw_pict_at(d + 512, n - 512, frame);
        *start = 512;
    }
    if (r != kVwOk) { /* read at 512, a picture without the header gives nonsense */
        int own[4], bare = vw_pict_at(d, n, own), i;
        if (bare == kVwOk || (r == kVwDamaged && bare != kVwDamaged)) {
            r = bare;
            *start = 0;
            for (i = 0; i < 4; i++)
                frame[i] = own[i];
        }
    }
    return r;
}

#endif /* COPLAND_VIEWER_PICT_H */
