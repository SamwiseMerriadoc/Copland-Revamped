/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_sit_test.c — a test of gp_sit.c that needs no Copland files (`make test`). It writes a small
 * classic StuffIt archive in memory: a folder, a file with a stored data fork and a name outside
 * ASCII, and a file whose two forks use method 13, one with a built-in code set and one with
 * codes carried in the stream (literals, short and long matches, the end symbol). The encoder
 * here is independent of the reader except for the format constants it includes. Then it checks
 * what gp_sit_read() returns, and that damaged copies are refused.
 */
#include "gp_sit.c" /* the reader itself, with its tables */

#include <stdio.h>

static int fails;
#define CHECK(c, msg)                                                                              \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            printf("FAIL: %s\n", msg);                                                             \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

/* ---- a CRC-16 of its own (bit by bit), to check the reader's table form */
static unsigned crc_bits(const unsigned char *p, size_t n)
{
    unsigned c = 0;
    int k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = c & 1 ? (c >> 1) ^ 0xA001u : c >> 1;
    }
    return c;
}

/* ---- bit writer, least-significant bit first */
typedef struct {
    unsigned char b[4096];
    size_t pos;
} wbits;

static void put_bit(wbits *w, unsigned v)
{
    if (v)
        w->b[w->pos >> 3] |= (unsigned char)(1u << (w->pos & 7));
    w->pos++;
}
static void put_raw(wbits *w, unsigned v, int n) /* bit 0 first, as bitsn() reads */
{
    int i;
    for (i = 0; i < n; i++)
        put_bit(w, (v >> i) & 1u);
}

/* canonical codes, as the format defines them (most significant bit first) */
typedef struct {
    uint32_t code[NSYM];
    int len[NSYM];
} enc_t;

static void enc_from_lengths(enc_t *e, const int *len, int n)
{
    uint32_t c = 0;
    int l, s;
    memset(e, 0, sizeof *e);
    for (l = 1; l <= MAXLEN; l++) {
        for (s = 0; s < n; s++)
            if (len[s] == l) {
                e->code[s] = c++;
                e->len[s] = l;
            }
        c <<= 1;
    }
}
static void put_sym(wbits *w, const enc_t *e, int s)
{
    int k;
    CHECK(e->len[s] > 0, "the test needs a symbol the code does not have");
    for (k = e->len[s] - 1; k >= 0; k--)
        put_bit(w, (e->code[s] >> k) & 1u);
}
static void put_meta(wbits *w, int s) { put_raw(w, META_CODE[s], META_LEN[s]); }

/* one match: length via the literal/length code, then the offset */
static void put_match(wbits *w, const enc_t *lit, const enc_t *off, int length, int offset)
{
    int bl = 0, d = offset - 1;
    if (length <= 64) {
        put_sym(w, lit, 0x100 + length - 3);
    } else {
        put_sym(w, lit, 0x13e);
        put_raw(w, (unsigned)(length - 65), 10);
    }
    if (offset == 1) {
        put_sym(w, off, 0);
    } else if (offset == 2) {
        put_sym(w, off, 1);
    } else {
        while ((d >> bl) > 1)
            bl++;
        bl++; /* offset = (1 << (bl - 1)) + extra + 1 */
        put_sym(w, off, bl + 0);
        put_raw(w, (unsigned)(offset - 1 - (1 << (bl - 1))), bl - 1);
    }
}

/* ---- the forks */
static const char PLAIN[] = "Copland test file, stored as is.\n";
static unsigned char expect_a[512], expect_b[512];
static size_t na, nb;
/* where, in each method-13 fork, the bytes start that the reader never reads: it stops at the
 * fork's length, so the end symbol and the padding after it are not checked */
static size_t tail_a, tail_b;

/* data fork: built-in set 1 */
static size_t make_builtin(unsigned char *out)
{
    wbits w;
    enc_t first, second, off;
    const char *lead = "Copland ";
    size_t i;
    memset(&w, 0, sizeof w);
    enc_from_lengths(&first, FIRST_LEN[0], NSYM);
    enc_from_lengths(&second, SECOND_LEN[0], NSYM);
    enc_from_lengths(&off, OFFSET_LEN[0], OFFSET_SIZE[0]);
    for (i = 0; lead[i]; i++) { /* literals: the first code */
        put_sym(&w, &first, (unsigned char)lead[i]);
        expect_a[na++] = (unsigned char)lead[i];
    }
    put_match(&w, &first, &off, 16, 8); /* after a literal: the first code */
    for (i = 0; i < 16; i++, na++)
        expect_a[na] = expect_a[na - 8];
    put_match(&w, &second, &off, 100, 3); /* after a match: the second code; a long length */
    for (i = 0; i < 100; i++, na++)
        expect_a[na] = expect_a[na - 3];
    put_sym(&w, &second, '!');
    expect_a[na++] = '!';
    tail_a = 1 + w.pos / 8;
    put_sym(&w, &first, 0x140); /* the end */
    out[0] = 0x10;              /* set 1 */
    memcpy(out + 1, w.b, (w.pos + 7) / 8);
    return 1 + (w.pos + 7) / 8;
}

/* resource fork: codes in the stream; every literal/length symbol 9 bits, offsets 4 bits */
static size_t make_dynamic(unsigned char *out)
{
    wbits w;
    enc_t lit, off;
    int lens[NSYM], olens[10], i;
    const char *lead = "dynamic codes, ";
    memset(&w, 0, sizeof w);
    /* the 321 lengths: 9 (meta symbol 8), then four repeats of 73 and one of 23 (meta 36) */
    put_meta(&w, 8);
    for (i = 0; i < 4; i++) {
        put_meta(&w, 36);
        put_raw(&w, 63, 6);
    }
    put_meta(&w, 36);
    put_raw(&w, 13, 6);
    /* the 10 offset lengths: 4 (meta symbol 3), then a repeat of 8 (meta 35) */
    put_meta(&w, 3);
    put_meta(&w, 35);
    put_raw(&w, 6, 3);
    for (i = 0; i < NSYM; i++)
        lens[i] = 9;
    for (i = 0; i < 10; i++)
        olens[i] = 4;
    enc_from_lengths(&lit, lens, NSYM);
    enc_from_lengths(&off, olens, 10);
    for (i = 0; lead[i]; i++) {
        put_sym(&w, &lit, (unsigned char)lead[i]);
        expect_b[nb++] = (unsigned char)lead[i];
    }
    put_match(&w, &lit, &off, 30, 15);
    for (i = 0; i < 30; i++, nb++)
        expect_b[nb] = expect_b[nb - 15];
    put_match(&w, &lit, &off, 5, 1); /* offset 1: a run */
    for (i = 0; i < 5; i++, nb++)
        expect_b[nb] = expect_b[nb - 1];
    tail_b = 1 + w.pos / 8;
    put_sym(&w, &lit, 0x140);
    out[0] = 0x08; /* codes follow; the second code is the first; 10 offset symbols */
    memcpy(out + 1, w.b, (w.pos + 7) / 8);
    return 1 + (w.pos + 7) / 8;
}

/* ---- the archive */
static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

static size_t header(unsigned char *h, int rm, int dm, const char *name, const char *type,
                     const char *creator, unsigned flags, uint32_t rl, uint32_t dl, uint32_t rcl,
                     uint32_t dcl, unsigned rcrc, unsigned dcrc)
{
    memset(h, 0, 112);
    h[0] = (unsigned char)rm;
    h[1] = (unsigned char)dm;
    h[2] = (unsigned char)strlen(name);
    memcpy(h + 3, name, strlen(name));
    if (type) {
        memcpy(h + 66, type, 4);
        memcpy(h + 70, creator, 4);
        put16(h + 74, flags);
    }
    put32(h + 84, rl);
    put32(h + 88, dl);
    put32(h + 92, rcl);
    put32(h + 96, dcl);
    put16(h + 100, rcrc);
    put16(h + 102, dcrc);
    put16(h + 110, crc_bits(h, 110));
    return 112;
}

static size_t skip_from[2], skip_to[2]; /* the unread tails, as archive offsets */

static size_t build(unsigned char *a)
{
    unsigned char da[600], rb[600];
    size_t n = 22, lda, lrb;
    memset(a, 0, 22);
    memcpy(a, "SIT!", 4);
    put16(a + 4, 1);
    memcpy(a + 10, "rLau", 4);
    a[14] = 2;
    n += header(a + n, 32, 32, "Test Folder", NULL, NULL, 0, 0, 0, 0, 0, 0, 0);
    n += header(a + n, 0, 0, "Caf\x8e", "TEXT", "ttxt", 0x0100, 0, sizeof PLAIN - 1, 0,
                sizeof PLAIN - 1, 0, crc_bits((const unsigned char *)PLAIN, sizeof PLAIN - 1));
    memcpy(a + n, PLAIN, sizeof PLAIN - 1);
    n += sizeof PLAIN - 1;
    lda = make_builtin(da);
    lrb = make_dynamic(rb);
    n += header(a + n, 13, 13, "Both \xAA Forks", "APPL", "CpTs", 0x2000, (uint32_t)nb, (uint32_t)na,
                (uint32_t)lrb, (uint32_t)lda, crc_bits(expect_b, nb), crc_bits(expect_a, na));
    memcpy(a + n, rb, lrb);
    skip_from[0] = n + tail_b;
    skip_to[0] = n + lrb;
    n += lrb;
    memcpy(a + n, da, lda);
    skip_from[1] = n + tail_a;
    skip_to[1] = n + lda;
    n += lda;
    n += header(a + n, 33, 33, "Test Folder", NULL, NULL, 0, 0, 0, 0, 0, 0, 0);
    put32(a + 6, (uint32_t)n);
    return n;
}

/* ---- what the reader gives */
static int seen, quiet;
static int cb(void *ud, gp_sit_entry *e)
{
    char path[256] = "", part[200];
    int i;
    (void)ud;
    if (quiet)
        return 0;
    for (i = 0; i < e->depth; i++) {
        gp_macroman_to_utf8(e->name[i], part, sizeof part);
        if (i)
            strcat(path, "/");
        strcat(path, part);
    }
    if (seen == 0) {
        CHECK(e->is_dir && strcmp(path, "Test Folder") == 0, "the folder");
    } else if (seen == 1) {
        CHECK(!e->is_dir && strcmp(path, "Test Folder/Caf\xC3\xA9") == 0, "a Mac OS Roman name as UTF-8");
        CHECK(e->data_len == sizeof PLAIN - 1 && memcmp(e->data, PLAIN, e->data_len) == 0, "a stored fork");
        CHECK(e->rsrc == NULL && e->rsrc_len == 0, "an empty fork");
        CHECK(memcmp(e->finfo, "TEXTttxt\x01\x00\0\0\0\0\0\0", 16) == 0, "type, creator, flags");
    } else if (seen == 2) {
        CHECK(strcmp(path, "Test Folder/Both \xE2\x84\xA2 Forks") == 0, "a name with a trademark sign");
        CHECK(e->data_len == na && memcmp(e->data, expect_a, na) == 0, "method 13, built-in set");
        CHECK(e->rsrc_len == nb && memcmp(e->rsrc, expect_b, nb) == 0, "method 13, codes in the stream");
        free(e->data); /* the callback may take a buffer */
        e->data = NULL;
    }
    seen++;
    return 0;
}

int main(void)
{
    static unsigned char a[4096], b[4096];
    char why[256];
    size_t n = build(a), i;
    int rc;

    rc = gp_sit_read(a, n, cb, NULL, why, sizeof why);
    CHECK(rc == 0, why);
    CHECK(seen == 3, "three entries");
    printf("archive %zu bytes; method-13 forks %zu and %zu bytes unpacked\n", n, na, nb);

    /* damaged copies: each byte the reader checks, one at a time, changed; all must be refused.
     * Not checked: the entry count (4..5), the version and its spare bytes (14..21) and the
     * unread tails of the method-13 forks. */
    {
        unsigned refused = 0, total = 0;
        quiet = 1;
        for (i = 0; i < n; i++) {
            if ((i >= 4 && i < 6) || (i >= 14 && i < 22) || (i >= skip_from[0] && i < skip_to[0]) ||
                (i >= skip_from[1] && i < skip_to[1]))
                continue;
            memcpy(b, a, n);
            b[i] ^= 0x5A;
            total++;
            if (gp_sit_read(b, n, cb, NULL, why, sizeof why) != 0)
                refused++;
            else
                printf("  not refused: byte %zu\n", i);
        }
        quiet = 0;
        printf("damaged copies refused: %u of %u\n", refused, total);
        CHECK(refused == total, "every damaged copy is refused");
    }
    rc = gp_sit_read(a, n - 1, cb, NULL, why, sizeof why);
    CHECK(rc != 0, "a cut archive is refused");
    printf("%s\n", fails ? "gp_sit test: FAILED" : "gp_sit test: PASS");
    return fails != 0;
}
