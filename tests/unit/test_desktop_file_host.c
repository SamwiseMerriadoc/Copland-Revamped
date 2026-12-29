/* SPDX-License-Identifier: GPL-3.0-only */
/* desktop_file.h: registering a program in a volume's "Desktop" resource file. Synthetic forks only. */
#include <stdio.h>
#include <stdlib.h>

#include "coplandhost/rsrc.h"

#include "../../tools/host/goldenpatch/desktop_file.h"

static int checks, failures;
#define CHECK(c)                                                                                                   \
    do {                                                                                                           \
        checks++;                                                                                                  \
        if (!(c)) {                                                                                                \
            failures++;                                                                                            \
            if (failures < 30)                                                                                     \
                printf("FAIL line %d: %s\n", __LINE__, #c);                                                       \
        }                                                                                                          \
    } while (0)

/* The fork of an unused "Desktop" file, as on D11E4's disks: a map with no types. */
static uint8_t empty_fork[286];

static void make_empty_fork(void)
{
    static const uint8_t head[16] = { 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 30 };
    static const uint8_t map_end[6] = { 0, 28, 0, 30, 0xFF, 0xFF }; /* type list, names, no types */

    memcpy(empty_fork, head, sizeof head);
    memcpy(empty_fork + 256, head, sizeof head);
    memcpy(empty_fork + 256 + 24, map_end, sizeof map_end);
}

static const uint8_t icon_a[256] = { 0xAA }, icon_b[256] = { 0xBB }, small_a[64] = { 0x11 };
static const uint8_t types[3][4] = { { 'A', 'P', 'P', 'L' }, { 'T', 'E', 'X', 'T' }, { 'G', 'I', 'F', 'f' } };
static const uint8_t type_icon[3] = { 0, 1, 1 };
static const dt_icon icons[3] = { { { 'I', 'C', 'N', '#' }, 0, icon_a, sizeof icon_a },
                                  { { 'I', 'C', 'N', '#' }, 1, icon_b, sizeof icon_b },
                                  { { 'i', 'c', 's', '#' }, 0, small_a, sizeof small_a } };

static dt_program program(uint32_t folder)
{
    dt_program p;

    memset(&p, 0, sizeof p);
    memcpy(p.creator, "CpVw", 4);
    p.folder_id = folder;
    p.name = "Viewer";
    p.types = types;
    p.type_icon = type_icon;
    p.n_types = 3;
    p.icons = icons;
    p.n_icons = 3;
    p.n_families = 2;
    return p;
}

static const uint8_t *get(const ch_buf *f, const char *type, int id, size_t *len)
{
    const uint8_t *d = NULL;

    if (ch_rsrc_get(f->p, f->len, type, (int16_t)id, &d, len) != 1)
        return NULL;
    return d;
}

/* What the Finder does with the file: APPL entry -> signature -> bundle -> FREF and icon of a file type. */
static void finder_reads(const ch_buf *f, uint32_t folder)
{
    const uint8_t *a, *s, *b, *d;
    size_t al = 0, sl = 0, bl = 0, dl = 0;
    int bundle;

    a = get(f, "APPL", 0, &al);
    CHECK(a != NULL && al >= 16 && memcmp(a, "CpVw", 4) == 0 && dt_rd32(a + 4) == folder && a[8] == 6 &&
          memcmp(a + 9, "Viewer", 6) == 0 && a[15] == 0);
    s = get(f, "CpVw", 0, &sl);
    CHECK(s != NULL && sl == 6 && dt_rd32(s) == 0x77231199u);
    if (s == NULL || sl != 6)
        return;
    bundle = (int)dt_rd16(s + 4);
    b = get(f, "BNDL", bundle, &bl);
    CHECK(b != NULL && bl == 4 + 2 + 2 + (4 + 2 + 2 * 4) + (4 + 2 + 3 * 4) && memcmp(b, "CpVw", 4) == 0);
    if (b == NULL || bl < 40)
        return;
    CHECK(memcmp(b + 8, "ICN#", 4) == 0 && dt_rd16(b + 12) == 1);
    CHECK(memcmp(b + 22, "FREF", 4) == 0 && dt_rd16(b + 26) == 2);
    /* FREF of local 1 is TEXT with local icon 1, whose ICN# is the document icon */
    d = get(f, "FREF", (int)dt_rd16(b + 28 + 4 + 2), &dl);
    CHECK(d != NULL && dl == 7 && memcmp(d, "TEXT", 4) == 0 && dt_rd16(d + 4) == 1);
    d = get(f, "ICN#", (int)dt_rd16(b + 14 + 4 + 2), &dl);
    CHECK(d != NULL && dl == 256 && d[0] == 0xBB);
    d = get(f, "ics#", (int)dt_rd16(b + 14 + 2), &dl);
    CHECK(d != NULL && dl == 64 && d[0] == 0x11);
}

static size_t appl_count(const ch_buf *f)
{
    size_t len = 0, o = 0, n = 0;
    const uint8_t *a = get(f, "APPL", 0, &len);

    while (a != NULL && o + 10 <= len) {
        o += 8u + (((size_t)a[o + 8] + 2u) & ~(size_t)1);
        n++;
    }
    CHECK(a == NULL || o == len);
    return n;
}

static void on_empty(void)
{
    dt_program p = program(534);
    ch_buf out, again;
    size_t total = 0;

    ch_buf_init(&out);
    CHECK(dt_register(empty_fork, sizeof empty_fork, &p, &out) == DT_OK);
    finder_reads(&out, 534);
    CHECK(appl_count(&out) == 1);
    /* a second time: nothing doubles */
    ch_buf_init(&again);
    CHECK(dt_register(out.p, out.len, &p, &again) == DT_OK);
    finder_reads(&again, 534);
    CHECK(appl_count(&again) == 1);
    CHECK(ch_rsrc_count(again.p, again.len, "BNDL", &total) == 1);
    CHECK(ch_rsrc_count(again.p, again.len, "CpVw", &total) == 1);
    ch_buf_free(&again);
    ch_buf_free(&out);
    /* no fork at all: the same result as from the empty one */
    ch_buf_init(&out);
    CHECK(dt_register(NULL, 0, &p, &out) == DT_OK);
    finder_reads(&out, 534);
    ch_buf_free(&out);
}

/* A used Desktop file: other programs' entries, resources in our ID range, a CpVw entry for a copy elsewhere
 * and an old bundle of our creator. */
static void on_used(void)
{
    static const uint8_t appl[] = "proc" "\0\0\0\x1d" "\x0D" "SystemProcess"
                                  "CpVw" "\0\0\0\x07" "\x0B" "Viewer copy";
    static const uint8_t other_sig[6] = { 0x77, 0x23, 0x11, 0x99, 0x4E, 0x20 };
    static const uint8_t other_bndl[] = "PtSr" "\0\0" "\0\0" "ICN#" "\0\0" "\0\0" "\x4E\x20";
    static const uint8_t our_old_sig[6] = { 0x77, 0x23, 0x11, 0x99, 0x01, 0x00 };
    static const uint8_t our_old_bndl[] = "CpVw" "\0\0" "\0\0" "ICN#" "\0\0" "\0\0" "\x01\x00";
    static const uint8_t keep[4] = { 1, 2, 3, 4 };
    ch_resource res[7];
    ch_buf in, out;
    dt_program p = program(534);
    const uint8_t *d;
    size_t len = 0, total = 0;

#define R(i, t, ident, bytes, count) (memcpy(res[i].type, t, 4), res[i].id = (ident), res[i].data = (bytes), res[i].len = (count))
    R(0, "PtSr", 0, other_sig, sizeof other_sig);
    R(1, "BNDL", 100, other_bndl, sizeof other_bndl - 1);
    R(2, "ICN#", 20000, keep, sizeof keep);
    R(3, "APPL", 0, appl, sizeof appl - 1);
    R(4, "CpVw", 0, our_old_sig, sizeof our_old_sig);
    R(5, "BNDL", 101, our_old_bndl, sizeof our_old_bndl - 1);
    R(6, "STR ", -5, keep, 0);
#undef R
    ch_buf_init(&in);
    ch_rsrc_build(res, 7, &in);
    ch_buf_init(&out);
    CHECK(dt_register(in.p, in.len, &p, &out) == DT_OK);
    finder_reads(&out, 534);
    CHECK(appl_count(&out) == 3);
    d = get(&out, "APPL", 0, &len);
    CHECK(d != NULL && len > 24 && memcmp(d + len - (sizeof appl - 1), appl, sizeof appl - 1) == 0);
    d = get(&out, "PtSr", 0, &len);
    CHECK(d != NULL && len == 6 && memcmp(d, other_sig, 6) == 0);
    d = get(&out, "BNDL", 100, &len);
    CHECK(d != NULL && len == sizeof other_bndl - 1);
    CHECK(get(&out, "BNDL", 101, &len) == NULL);
    d = get(&out, "ICN#", 20000, &len);
    CHECK(d != NULL && len == 4 && d[0] == 1);
    CHECK(get(&out, "STR ", -5, &len) != NULL && len == 0);
    CHECK(ch_rsrc_count(out.p, out.len, "ICN#", &total) == 3);
    ch_buf_free(&out);
    ch_buf_free(&in);
}

/* Names and attributes of what was there survive. */
static void names_and_attributes(void)
{
    ch_buf in, out;
    dt_res r[1];
    dt_program p = program(2);
    static const uint8_t name[] = "\x05" "hello";
    static const uint8_t body[3] = { 9, 8, 7 };
    dt_res back[64];
    long n, i;
    int seen = 0, ours = 0;

    memcpy(r[0].type, "zzzz", 4);
    r[0].id = 7;
    r[0].attr = 0x58;
    r[0].name = name;
    r[0].data = body;
    r[0].len = sizeof body;
    ch_buf_init(&in);
    CHECK(dt_build(NULL, 0, r, 1, &in) == DT_OK);
    ch_buf_init(&out);
    CHECK(dt_register(in.p, in.len, &p, &out) == DT_OK);
    n = dt_parse(out.p, out.len, back, 64);
    CHECK(n > 1);
    for (i = 0; i < n; i++) {
        if (dt_is(&back[i], "zzzz", 7))
            seen = back[i].attr == 0x58 && back[i].name != NULL && memcmp(back[i].name, name, 6) == 0 &&
                   back[i].len == 3 && memcmp(back[i].data, body, 3) == 0;
        if (dt_is(&back[i], "APPL", 0))
            ours = back[i].attr == 0x04 && back[i].name == NULL;
        else if (!dt_is(&back[i], "zzzz", 7))
            CHECK(back[i].attr == 0x24);
    }
    CHECK(seen && ours);
    ch_buf_free(&out);
    ch_buf_free(&in);
}

static void refused(void)
{
    static const uint8_t short_appl[] = "abcd" "\0\0\0\x02" "\x1F" "x";
    ch_resource res;
    ch_buf in, out;
    dt_program p = program(2);
    size_t i;
    uint32_t seed = 1;

    ch_buf_init(&out);
    CHECK(dt_register(empty_fork, 10, &p, &out) == DT_MALFORMED);
    CHECK(dt_register(empty_fork, 200, &p, &out) == DT_MALFORMED);
    memcpy(res.type, "APPL", 4);
    res.id = 0;
    res.data = short_appl;
    res.len = sizeof short_appl - 1;
    ch_buf_init(&in);
    ch_rsrc_build(&res, 1, &in);
    CHECK(dt_register(in.p, in.len, &p, &out) == DT_MALFORMED);
    CHECK(out.len == 0);
    ch_buf_free(&in);

    /* damaged forks: any answer, no read outside the fork (run with a sanitizer to see one) */
    ch_buf_init(&in);
    CHECK(dt_register(NULL, 0, &p, &in) == DT_OK);
    for (i = 0; i < 20000; i++) {
        uint8_t *copy;
        size_t len, at, k;

        seed = seed * 1103515245u + 12345u;
        len = (i & 3) ? in.len : seed % in.len;
        copy = (uint8_t *)malloc(len ? len : 1);
        if (copy == NULL)
            break;
        memcpy(copy, in.p, len);
        for (k = 0; k < 1 + i % 5 && len != 0; k++) {
            seed = seed * 1103515245u + 12345u;
            at = (seed >> 8) % len;
            if (k & 1) /* aim at the map */
                at = len - 1 - (seed >> 8) % (len < 120 ? len : 120);
            copy[at] = (uint8_t)seed;
        }
        {
            ch_buf got;
            int rc;

            ch_buf_init(&got);
            rc = dt_register(copy, len, &p, &got);
            CHECK(rc == DT_OK || rc == DT_MALFORMED || rc == DT_TOO_BIG);
            ch_buf_free(&got);
        }
        free(copy);
    }
    ch_buf_free(&in);
    ch_buf_free(&out);
}

int main(void)
{
    make_empty_fork();
    on_empty();
    on_used();
    names_and_attributes();
    refused();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
