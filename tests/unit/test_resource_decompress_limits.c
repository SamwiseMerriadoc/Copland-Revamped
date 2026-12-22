/*
 * test_resource_decompress_limits.c — the bounded resource decompressors (F-38), compiled for the host from
 * the same source as the PowerPC code. Every input is synthetic: no Apple data.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "resource_decompress_limits.h"

#define H 256u
#define TS 64

static uint8_t words[358], defaults[512];
static int failures;

/* Runs one stream. The block is exactly H bytes with the compressed data at its end, and the table exactly
 * tsize bytes, so that a sanitizer build sees any byte outside them. Returns the status. */
static int run(int greggy, const uint8_t *comp, size_t n, const uint8_t *hdr, int tsize, uint8_t *out,
               uint32_t h)
{
    uint8_t *block = malloc(h ? h : 1), *table = malloc(tsize > 0 ? (size_t)tsize : 1);
    int16_t st16 = 0;
    int32_t st32 = 0;

    if (!block || !table)
        exit(2);
    memset(block, 0xAA, h);
    memset(table, 0x55, tsize > 0 ? (size_t)tsize : 1);
    memcpy(block + h - n, comp, n);
    if (greggy)
        rdl_greggy(block + h - n, block, hdr, 0, h, &st32, defaults);
    else
        rdl_donn(block + h - n, block, table, tsize, h, &st16, words);
    memcpy(out, block, h);
    free(block);
    free(table);
    return greggy ? (int)st32 : st16;
}

static void good(const char *name, int greggy, const uint8_t *comp, size_t n, const uint8_t *hdr,
                 const uint8_t *want, size_t wn)
{
    uint8_t out[H];
    int st = run(greggy, comp, n, hdr, TS, out, H);

    if (st != 0 || memcmp(out, want, wn) != 0 || (wn < H - n && out[wn] != 0xAA)) {
        printf("FAIL %s: status %d or wrong bytes\n", name, st);
        failures++;
    }
}

static void bad(const char *name, int greggy, const uint8_t *comp, size_t n, const uint8_t *hdr, int tsize,
                uint32_t h)
{
    uint8_t out[H];
    int st = run(greggy, comp, n, hdr, tsize, out, h);

    if (st != RDL_CANT_DECOMPRESS) {
        printf("FAIL %s: status %d, expected -186\n", name, st);
        failures++;
    }
}

#define GOOD(name, comp, want) good(name, 0, comp, sizeof comp, NULL, want, sizeof want)
#define BAD(name, comp, tsize) bad(name, 0, comp, sizeof comp, NULL, tsize, H)

/* an 18-byte header: expanded size, table count - 1, flags */
static void header(uint8_t *h, uint32_t usize, unsigned count, unsigned flags)
{
    memset(h, 0, 18);
    h[10] = (uint8_t)(usize >> 8);
    h[11] = (uint8_t)usize;
    h[16] = (uint8_t)count;
    h[17] = (uint8_t)flags;
}

static void donn_cases(void)
{
    static const uint8_t lit[] = { 0x02, 1, 2, 3, 4, 0x00, 0x01, 5, 6, 0xFF };
    static const uint8_t lit_w[] = { 1, 2, 3, 4, 5, 6 };
    static const uint8_t rem[] = { 0x11, 'a', 'b', 0x10, 0x02, 'c', 'd', 'e', 'f', 0x23, 0x24,
                                   0x22, 0xFF, 0xD8, 0xFF };
    static const uint8_t rem_w[] = { 'a', 'b', 'c', 'd', 'e', 'f', 'a', 'b', 'c', 'd', 'e', 'f', 'a', 'b' };
    static const uint8_t tab[] = { 0x4B, 0xFD, 0xFF };
    static const uint8_t tab_w[] = { 0x10, 0x11, 0x12, 0x13 };
    static const uint8_t seg[] = { 0xFE, 0x00, 0x01, 0x01, 0x10, 0xFF };
    static const uint8_t seg_w[] = { 0x3F, 0x3C, 0, 1, 0xA9, 0xF0, 0, 16,
                                     0x3F, 0x3C, 0, 1, 0xA9, 0xF0 };
    static const uint8_t bsr[] = { 0xFE, 0x01, 0x20, 0x00, 0x01, 0x10, 0x05, 0xFF };
    static const uint8_t bsr_w[] = { 0x61, 0, 0, 0x20, 0x4E, 0xED, 0, 0x10, 0x61, 0, 0, 0x18, 0x4E, 0xED, 0, 5 };
    static const uint8_t runs[] = { 0xFE, 2, 7, 2, 0xFE, 3, 9, 1, 0xFF };
    static const uint8_t runs_w[] = { 7, 7, 7, 0, 9, 0, 9 };
    static const uint8_t d4[] = { 0xFE, 4, 10, 2, 0x01, 0xFF, 0xFF };
    static const uint8_t d4_w[] = { 0, 10, 0, 11, 0, 10 };
    static const uint8_t d5[] = { 0xFE, 5, 10, 1, 0x7F, 0xFF };
    static const uint8_t d5_w[] = { 0, 10, 0, 137 };
    static const uint8_t d6[] = { 0xFE, 6, 0xFF, 0, 1, 0, 0, 1, 2, 0xFF };
    static const uint8_t d6_w[] = { 0, 1, 0, 0, 0, 1, 0, 2 };
    static const uint8_t none[] = { 0xFE, 7, 0xFF };
    static const uint8_t no_end[] = { 0x01, 1, 2 };
    static const uint8_t short_lit[] = { 0x08, 1, 2, 0xFF };
    static const uint8_t short_num[] = { 0x00, 0xFF, 0 };
    static const uint8_t long_run[] = { 0xFE, 2, 7, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t long_delta[] = { 0xFE, 6, 0, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0, 0xFF };
    static const uint8_t recall_none[] = { 0x23, 0xFF };
    static const uint8_t recall_far[] = { 0x22, 0x80, 0x00, 0xFF };
    static const uint8_t remember_big[] = { 0x10, 0x20 };
    static const uint8_t small_run[] = { 0xFE, 2, 7, 20, 0xFF };
    uint8_t big[2 + 64 + 1], tw[4];
    size_t i;

    GOOD("literals", lit, lit_w);
    GOOD("remember and recall", rem, rem_w);
    memcpy(tw, words, 2);
    memcpy(tw + 2, words + 2 * (0xFD - 0x4B), 2);
    if (memcmp(tw, tab_w, 4) != 0)
        failures++;
    good("constant words", 0, tab, sizeof tab, NULL, tw, 4);
    GOOD("segment entries", seg, seg_w);
    GOOD("branch pairs", bsr, bsr_w);
    GOOD("repeated values", runs, runs_w);
    GOOD("byte deltas", d4, d4_w);
    GOOD("word deltas", d5, d5_w);
    GOOD("long deltas", d6, d6_w);
    good("unknown extension", 0, none, sizeof none, NULL, none, 0);
    BAD("no end mark", no_end, TS);
    BAD("literal past the data", short_lit, TS);
    BAD("number past the data", short_num, TS);
    BAD("run past the block", long_run, TS);
    BAD("deltas past the block", long_delta, TS);
    BAD("recall of nothing", recall_none, TS);
    BAD("recall far below", recall_far, TS);
    BAD("recall with no table", recall_none, 2);
    BAD("remember with no table", rem, 2);
    BAD("remember larger than the table", rem, 8);
    BAD("remember past the data", remember_big, TS);
    big[0] = 0x10;
    big[1] = 60; /* 120 bytes: more than a table of 64 */
    for (i = 2; i < sizeof big; i++)
        big[i] = 0;
    BAD("remember too long", big, TS);
    bad("run past a small block", 0, small_run, sizeof small_run, NULL, TS, 16); /* 21 bytes into 16 */
}

static void greggy_cases(void)
{
    static const uint8_t plain[] = { 0, 2, 'z' };
    static const uint8_t own[] = { 'A', 'B', 'C', 'D', 1, 0, 'z' };
    static const uint8_t own_w[] = { 'C', 'D', 'A', 'B', 'z' };
    static const uint8_t mapped[] = { 0x80, 1, 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r',
                                      0x40, 's', 't', 2, 'z' };
    static const uint8_t literal_group[] = { 0, '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c',
                                             'd', 'e', 'f' };
    uint8_t hdr[18], want[32];

    header(hdr, 5, 0, 0);
    memcpy(want, defaults, 2);
    memcpy(want + 2, defaults + 4, 2);
    want[4] = 'z';
    good("default table", 1, plain, sizeof plain, hdr, want, 5);
    header(hdr, 5, 1, 1);
    good("own table", 1, own, sizeof own, hdr, own_w, 5);
    header(hdr, 21, 0, 2); /* 10 words: a group of 8 and 2 more, then the odd byte */
    memcpy(want, defaults + 2, 2);
    memcpy(want + 2, "efghijklmnopqr", 14);
    memcpy(want + 16, "st", 2);
    memcpy(want + 18, defaults + 4, 2);
    want[20] = 'z';
    good("bit maps", 1, mapped, sizeof mapped, hdr, want, 21);
    header(hdr, 16, 0, 2);
    good("literal group", 1, literal_group, sizeof literal_group, hdr, literal_group + 1, 16);
    header(hdr, 8, 0, 0);
    bad("words past the data", 1, plain, sizeof plain, hdr, 0, H);
    header(hdr, H + 1, 0, 0);
    bad("size larger than the block", 1, plain, sizeof plain, hdr, 0, H);
    header(hdr, 4, 200, 1);
    bad("table past the data", 1, own, sizeof own, hdr, 0, H);
    header(hdr, 16, 0, 2);
    bad("map past the data", 1, literal_group, 4, hdr, 0, H);
}

int main(void)
{
    unsigned i;

    for (i = 0; i < sizeof words; i++)
        words[i] = (uint8_t)(i + 1);
    words[0] = 0x10;
    words[1] = 0x11;
    words[356] = 0x12;
    words[357] = 0x13;
    for (i = 0; i < sizeof defaults; i++)
        defaults[i] = (uint8_t)(i * 3u + 1u);
    donn_cases();
    greggy_cases();
    printf("%s\n", failures ? "resource_decompress_limits: FAIL" : "resource_decompress_limits: PASS");
    return failures != 0;
}
