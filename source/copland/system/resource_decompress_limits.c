/*
 * resource_decompress_limits.c — the Resource Manager's two decompressors, with limits (F-38, 2026-12-22).
 *
 * DEVIATION from D11E4: DonnDecompress and GreggyDecompress follow the compressed data with no limit on what
 * they read, write or remember, and both callers read the compressed bytes to (block end - their length)
 * without checking that the length fits the block, so a damaged resource overwrites the heap. These routines
 * expand every well-formed resource to the same bytes and refuse the rest with -186 (CantDecompress).
 * goldenpatch writes this code over the two old routines; the two small stubs check the sizes before the
 * compressed bytes are read. RememberData and GetEncodedValue of D11E4 stay in the library with no caller.
 *
 * Not covered: a decompressor that a program brings along ('dcmp' code) has no limits, as on System 7.5.5.
 *
 * The same file is compiled for the host by the unit tests (the PowerPC entry code is left out there).
 * PowerPC build: see the Makefile rule for ResourceDecompressLimits.bin. It must not use r2, a data section,
 * a jump table, or any library routine: it lands inside another library's code section.
 */
#include <stddef.h>

#include "resource_decompress_limits.h"

#ifdef __powerpc__
#define RDL_DONN __attribute__((section(".donn")))
#define RDL_GREGGY __attribute__((section(".greggy")))
#else
#define RDL_DONN
#define RDL_GREGGY
#endif
#if defined(__GNUC__)
#define RDL_INLINE static inline __attribute__((always_inline))
#else
#define RDL_INLINE static __inline /* MSVC builds the host test */
#endif

/* 16 and 32 bits, big-endian, at any address: one instruction on the PowerPC, as in the old code */
#ifdef __powerpc__
typedef uint16_t __attribute__((may_alias, aligned(1))) rdl_u16;
typedef uint32_t __attribute__((may_alias, aligned(1))) rdl_u32;
RDL_INLINE uint32_t rd16(const uint8_t *p) { return *(const rdl_u16 *)p; }
RDL_INLINE void wr16(uint8_t *p, uint32_t v) { *(rdl_u16 *)p = (uint16_t)v; }
RDL_INLINE void wr32(uint8_t *p, uint32_t v) { *(rdl_u32 *)p = v; }
#else
RDL_INLINE uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
RDL_INLINE void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
RDL_INLINE void wr32(uint8_t *p, uint32_t v) { wr16(p, v >> 16); wr16(p + 2, v); }
#endif
RDL_INLINE uint32_t rd32(const uint8_t *p) { return rd16(p) << 16 | rd16(p + 2); }
RDL_INLINE int32_t s16(uint32_t v) { return (int16_t)(uint16_t)v; }

/* ---- version 8 ---------------------------------------------------------------------------------- */

typedef struct {
    const uint8_t *src;
    uint8_t *dst;
    const uint8_t *end; /* limit for both */
    uint8_t *table;     /* 16-bit: [0] entry count, [1] tsize, [k] start of entry k - 1 */
    int32_t tsize;
    int bad;
} donn_state;

/* A violation sets bad and moves src to end: every later read and copy then fails, so the loops stop. */
static RDL_DONN void donn_fail(donn_state *s)
{
    s->bad = 1;
    s->src = s->end;
}

static RDL_DONN uint32_t donn_byte(donn_state *s)
{
    if (s->src >= s->end) {
        donn_fail(s);
        return 0;
    }
    return *s->src++;
}

/* A number: one byte up to 0x7F; 0xFF and four bytes; else (b - 0xC0) * 256 + the next byte. */
static RDL_DONN int32_t donn_get(donn_state *s)
{
    uint32_t b = donn_byte(s);
    int32_t v;

    if (b <= 0x7Fu)
        return (int32_t)b;
    if (b == 0xFFu) {
        b = donn_byte(s);
        b = b << 8 | donn_byte(s);
        b = b << 8 | donn_byte(s);
        return (int32_t)(b << 8 | donn_byte(s));
    }
    v = ((int32_t)b - 0xC0) * 256;
    return s16((uint32_t)(v + (int32_t)donn_byte(s)));
}

/* n bytes, one at a time and forward: source and output share the block, so the order matters. */
static RDL_DONN void donn_copy(donn_state *s, const uint8_t *from, int32_t n)
{
    if (s->bad || n <= 0)
        return;
    if (n > s->end - s->dst) {
        donn_fail(s);
        return;
    }
    do
        *s->dst++ = *from++;
    while (--n);
}

/* n bytes of literal data */
static RDL_DONN void donn_literal(donn_state *s, int32_t n)
{
    if (n <= 0)
        return;
    if (n > s->end - s->src) {
        donn_fail(s);
        return;
    }
    donn_copy(s, s->src, n);
    if (!s->bad)
        s->src += n;
}

/* Put the next n source bytes at the top of the free part of the table (they are not consumed here).
 * It stands in the second area: the first one has no room left. */
static RDL_GREGGY void donn_remember(donn_state *s, int32_t n)
{
    uint32_t k, o;
    int32_t i;

    if (s->bad)
        return;
    if (s->tsize < 4 || n < 0 || n > s->end - s->src) {
        donn_fail(s);
        return;
    }
    k = rd16(s->table);
    if ((int32_t)(k + 2u) * 2 > s->tsize) {
        donn_fail(s);
        return;
    }
    wr16(s->table, k + 1u);
    o = (rd16(s->table + 2u * k) - (uint32_t)n) & 0xFFFFu;
    if ((int32_t)o + n > s->tsize) {
        donn_fail(s);
        return;
    }
    wr16(s->table + 2u * (k + 1u), o);
    for (i = 0; i < n; i++)
        s->table[o + (uint32_t)i] = s->src[i];
}

static RDL_DONN void donn_recall(donn_state *s, int32_t i)
{
    uint32_t top, from;

    if (s->bad)
        return;
    if (s->tsize < 4 || i < 0 || i + 2 > (int32_t)rd16(s->table) || (i + 3) * 2 > s->tsize) {
        donn_fail(s);
        return;
    }
    top = rd16(s->table + 2 * (i + 1));
    from = rd16(s->table + 2 * (i + 2));
    if (top <= from)
        return;
    if ((int32_t)top > s->tsize) {
        donn_fail(s);
        return;
    }
    donn_copy(s, s->table + from, (int32_t)(top - from));
}

/* one output unit of 1, 2 or 4 bytes */
static RDL_DONN void donn_put(donn_state *s, uint32_t v, int size)
{
    if (s->bad)
        return;
    if (size > s->end - s->dst) {
        donn_fail(s);
        return;
    }
    if (size == 1)
        *s->dst = (uint8_t)v;
    else if (size == 2)
        wr16(s->dst, v);
    else
        wr32(s->dst, v);
    s->dst += size;
}

/* opcode 0xFE: jump table entries, branch tables, repeated values and delta runs */
static RDL_DONN void donn_extended(donn_state *s)
{
    uint32_t x = donn_byte(s), v, b;
    int32_t c, a, step, size;

    if (x > 6u || s->bad)
        return;
    if (x == 0) { /* jump table entries of one segment */
        uint32_t seg = (uint32_t)donn_get(s), off = 6;

        c = s16((uint32_t)donn_get(s));
        for (;;) {
            if (c > 0)
                off += (uint32_t)s16((uint32_t)donn_get(s)) - 6u;
            donn_put(s, 0x3F3Cu, 2);
            donn_put(s, seg, 2);
            donn_put(s, 0xA9F0u, 2);
            if (c <= 0 || s->bad)
                return;
            donn_put(s, off, 2);
            c--;
        }
    }
    if (x == 1) { /* BSR/JMP pairs */
        a = s16((uint32_t)donn_get(s));
        step = s16((uint32_t)donn_get(s));
        c = s16((uint32_t)donn_get(s));
        b = (uint32_t)donn_get(s) & 0xFFFFu;
        for (;;) {
            donn_put(s, 0x6100u, 2);
            donn_put(s, (uint32_t)a, 2);
            donn_put(s, 0x4EEDu, 2);
            donn_put(s, b, 2);
            if (c <= 0 || s->bad)
                return;
            c--;
            a = s16((uint32_t)(a - 8));
            b = (step ? b + (uint32_t)step : (uint32_t)donn_get(s)) & 0xFFFFu;
        }
    }
    size = x == 2 ? 1 : x == 6 ? 4 : 2;
    v = (uint32_t)donn_get(s);
    if (x == 2 || x == 3) { /* one value, c + 1 times */
        for (c = donn_get(s); c >= 0 && !s->bad; c--)
            donn_put(s, v, size);
        return;
    }
    donn_put(s, v, size); /* 4, 5, 6: a first value, then c values each moved by a delta */
    for (c = donn_get(s); c > 0 && !s->bad; c--) {
        if (x == 4)
            v += (uint32_t)(int32_t)(int8_t)donn_byte(s);
        else if (x == 5)
            v += (uint32_t)s16((uint32_t)donn_get(s));
        else
            v += (uint32_t)donn_get(s);
        donn_put(s, v, size);
    }
}

RDL_DONN void rdl_donn(const uint8_t *src, uint8_t *dst, uint8_t *table, int32_t tsize, uint32_t h,
                       int16_t *status, const uint8_t *words)
{
    donn_state s;
    uint32_t op;
    int32_t n;

    s.src = src;
    s.dst = dst;
    s.end = dst + h;
    s.table = table;
    s.tsize = tsize;
    s.bad = 0;
    if (src < dst || src > s.end)
        donn_fail(&s);
    if (tsize >= 4) {
        wr16(table, 1);
        wr16(table + 2, (uint32_t)tsize);
    }
    while (!s.bad) {
        op = donn_byte(&s);
        if (s.bad)
            break;
        if (op == 0) { /* literal, counted in words */
            donn_literal(&s, s16((uint32_t)donn_get(&s)) * 2);
        } else if (op < 0x10u) {
            donn_literal(&s, (int32_t)op * 2);
        } else if (op < 0x20u) { /* literal that is remembered */
            if (op == 0x10u) {
                n = s16((uint32_t)donn_get(&s)) * 2;
                donn_remember(&s, s16((uint32_t)n));
            } else {
                n = (int32_t)(op - 0x10u) * 2;
                donn_remember(&s, n);
            }
            donn_literal(&s, n);
        } else if (op < 0x4Bu) { /* recall */
            if (op == 0x20u) {
                n = (int32_t)donn_byte(&s) + 0x28;
            } else if (op == 0x21u) {
                n = (int32_t)donn_byte(&s) + 0x128;
            } else if (op == 0x22u) {
                op = donn_byte(&s);
                n = s16((op << 8 | donn_byte(&s)) + 0x28u);
            } else {
                n = (int32_t)op - 0x23;
            }
            donn_recall(&s, n);
        } else if (op < 0xFEu) {
            donn_put(&s, rd16(words + 2u * (op - 0x4Bu)), 2);
        } else if (op == 0xFEu) {
            donn_extended(&s);
        } else {
            break;
        }
    }
    if (s.bad)
        *status = RDL_CANT_DECOMPRESS;
}

/* ---- the other versions -------------------------------------------------------------------------- */

RDL_GREGGY void rdl_greggy(const uint8_t *src, uint8_t *dst, const uint8_t *hdr, uint32_t unused, uint32_t h,
                           int32_t *status, const uint8_t *defaults)
{
    uint32_t own[128]; /* 512 bytes: up to 256 words brought by the data */
    uint8_t *ob = (uint8_t *)own;
    const uint8_t *end = dst + h, *table = defaults;
    uint32_t usize = rd32(hdr + 8), flags = hdr[17], words = usize >> 1, groups = 0, map = 0, i, bit = 8, in_map = 8;

    (void)unused;
    if (src < dst || src > end || usize > h)
        goto bad;
    if (flags & 1u) {
        uint32_t tsize = (hdr[16] + 1u) * 2u;

        if (tsize > (uint32_t)(end - src))
            goto bad;
        for (i = 0; i < 128u; i++)
            own[i] = 0;
        for (i = 0; i < tsize; i++)
            ob[i] = *src++;
        table = ob;
    }
    if (flags & 2u)
        groups = words >> 3; /* whole groups of 8 words, each with a bit map */
    for (;;) {
        /* bit: the next bit of the map, 7 down; 8 = a new map is needed */
        if (flags & 2u) {
            if (bit == 8u) {
                if (groups == 0 && (words & 7u) == 0)
                    break;
                in_map = groups ? 8u : (words & 7u);
                if (src >= end)
                    goto bad;
                map = *src++;
                bit = 0;
            }
            i = map & (0x80u >> bit);
        } else {
            if (words == 0)
                break;
            words--;
            i = 1;
        }
        if (i) { /* one table word */
            if (src >= end || 2 > end - dst)
                goto bad;
            i = *src++;
            wr16(dst, rd16(table + 2u * i));
            dst += 2;
        } else { /* two literal bytes */
            if (2 > end - src || 2 > end - dst)
                goto bad;
            *dst++ = *src++;
            *dst++ = *src++;
        }
        if ((flags & 2u) && ++bit == in_map) {
            if (groups == 0)
                break;
            groups--;
            bit = 8;
        }
    }
    if (usize & 1u) {
        if (src >= end || dst >= end)
            goto bad;
        *dst = *src;
    }
    return;
bad:
    *status = RDL_CANT_DECOMPRESS;
}

/* ---- PowerPC entry code -------------------------------------------------------------------------- */
#ifdef __powerpc__
/*
 * The entries stand where the old routines began and keep their arguments; each adds, before any frame is
 * made, what the old signature lacked: the block size (the caller's third argument, 32 bytes above the
 * caller's caller's SP), the address of the caller's status, and the constant table from the caller's TOC.
 *
 * The stubs stand in for the call that reads the compressed bytes (r3-r6 are its arguments). Unless the
 * compressed length and the expanded size both fit the block (unsigned, so negative values are refused) they
 * set the status to -186 and leave by the caller's own error exit; else they branch on to the call, whose
 * return goes to the caller as before. r2 and the caller's saved r2 at 20(r1) are not touched.
 */
__asm__(
    "    .section .donn.entry,\"ax\"\n"
    "    lwz     7,0(1)\n"
    "    lwz     7,32(7)\n"
    "    addi    8,1,60\n"
    "    lwz     9,-52(2)\n"
    "    b       rdl_donn\n"
    "    .section .greggy.entry,\"ax\"\n"
    "    lwz     7,0(1)\n"
    "    lwz     7,32(7)\n"
    "    addi    8,1,60\n"
    "    lwz     9,-44(2)\n"
    "    b       rdl_greggy\n"
    "    .section .stub.donn,\"ax\"\n"
    "    .globl  rdl_stub_donn\n"
    "rdl_stub_donn:\n"
    "    lwz     11,72(1)\n"      /* compressed length */
    "    lwz     12,144(1)\n"     /* block size */
    "    cmplw   11,12\n"
    "    bgt     1f\n"
    "    lwz     11,148(1)\n"     /* resource header */
    "    lwz     11,8(11)\n"      /* expanded size */
    "    cmplw   11,12\n"
    "    bgt     1f\n"
    "    b       rdl_read_call\n"
    "1:  li      0,-186\n"
    "    sth     0,60(1)\n"
    "    b       rdl_donn_exit\n" /* frees the work buffer and returns the status */
    "    .section .stub.greggy,\"ax\"\n"
    "    .globl  rdl_stub_greggy\n"
    "rdl_stub_greggy:\n"
    "    lwz     11,60(1)\n"      /* status of the size call */
    "    cmpwi   11,0\n"
    "    bne     1f\n"
    "    lwz     11,64(1)\n"
    "    lwz     12,160(1)\n"
    "    cmplw   11,12\n"
    "    bgt     1f\n"
    "    lwz     11,164(1)\n"
    "    lwz     11,8(11)\n"
    "    cmplw   11,12\n"
    "    bgt     1f\n"
    "    b       rdl_read_call\n"
    "1:  li      0,-186\n"
    "    stw     0,60(1)\n"
    "    b       rdl_greggy_exit\n"
    "    .previous\n");
#endif
