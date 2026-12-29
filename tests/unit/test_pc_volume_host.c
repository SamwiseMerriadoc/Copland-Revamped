/*
 * Host test of the PC disk core (source/copland/pcdisk): FAT12/16/32 and ISO 9660/Joliet in, a locked HFS
 * volume out. Images are made here (tools/host/mkpcdisk/pcfs_sample.h); the synthesized volumes are read with
 * libcoplandhost's HFS reader and checked with its checker (hfscheck). Asset-free.
 *
 *   test_pc_volume_host [OUT-DIR]   with OUT-DIR: also writes the sample images and their volumes there
 *
 * PCV_FUZZ_SECONDS (default 8) limits the random damage loop; its seed is fixed.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PFS_MAX_ITEMS 20500
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_check.h"
#include "hfs_name_order.h"
#include "pc_volume_test_dev.h"
#include "../../tools/host/mkpcdisk/pcdisk.h"
#include "../../tools/host/mkpcdisk/pcfs_sample.h"

static int gChecks, gFailures;
static const char *gWhere = "";
#define CHECK(x)                                                                   \
    do {                                                                           \
        gChecks++;                                                                 \
        if (!(x)) {                                                                \
            gFailures++;                                                           \
            if (gFailures < 60)                                                    \
                printf("FAIL line %d [%s]: %s\n", __LINE__, gWhere, #x);           \
        }                                                                          \
    } while (0)

static void *mem_alloc(void *ctx, uint32_t n)
{
    test_mem *m = (test_mem *)ctx;
    void *p;

    m->count++;
    if (m->fail_at != 0u && m->count >= m->fail_at)
        return NULL;
    p = malloc(n != 0u ? n : 1u);
    if (p != NULL) {
        memset(p, 0xA5, n);
        m->live++;
    }
    return p;
}

static void mem_free(void *ctx, void *p)
{
    ((test_mem *)ctx)->live--;
    free(p);
}

static int mount(test_dev *d, test_mem *m, const pcv_options *opt, pcv_volume **v)
{
    pcv_device dev;
    pcv_allocator al;

    test_device(d, &dev);
    al.ctx = m;
    al.alloc = mem_alloc;
    al.free = mem_free;
    return pcv_mount(&dev, &al, opt, v);
}

static uint32_t rnd_state = 0x2F6B1D39u;
static uint32_t rnd(uint32_t below)
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 17;
    rnd_state ^= rnd_state << 5;
    return below != 0u ? rnd_state % below : 0u;
}

/* The whole synthesized volume. A sector whose source cannot be read is zero and counted. */
static uint8_t *dump(pcv_volume *v, uint32_t *sectors, uint32_t *errors)
{
    pcv_info in;
    uint8_t *o;
    uint32_t s;

    pcv_get_info(v, &in);
    *sectors = in.sectors;
    *errors = 0;
    o = (uint8_t *)ch_xmalloc((size_t)in.sectors * 512u);
    for (s = 0; s < in.sectors; s += 64u) {
        uint32_t n = in.sectors - s < 64u ? in.sectors - s : 64u, k;
        if (pcv_read(v, s, n, o + (size_t)s * 512u) == PCV_OK)
            continue;
        for (k = s; k < s + n; k++)
            if (pcv_read(v, k, 1, o + (size_t)k * 512u) != PCV_OK) {
                memset(o + (size_t)k * 512u, 0, 512);
                (*errors)++;
            }
    }
    return o;
}

static int check_clean(const uint8_t *o, uint32_t sectors)
{
    ch_hfs_check r;
    size_t total, i;

    if (ch_hfs_check_mem(o, (size_t)sectors * 512u, &r) != 0) {
        printf("  hfscheck: %s\n", r.error);
        return 0;
    }
    total = ch_hfs_check_total(&r);
    for (i = 0; i < r.n_problems && i < 5u && gFailures < 60; i++)
        printf("  [%s] %s: %s\n", gWhere, r.problems[i].code, r.problems[i].text);
    ch_hfs_check_free(&r);
    return total == 0u;
}

/* ---- the volume through libcoplandhost's reader ----------------------------------------------------- */

typedef struct {
    ch_hfs hfs;
    ch_buf img, ct;
    ch_hfs_file *file;
    size_t n;
} reader;

static void reader_open(reader *r, uint8_t *o, uint32_t sectors)
{
    const uint8_t *m = o + 1024;
    uint16_t ext[6];
    int i;

    memset(r, 0, sizeof *r);
    r->img.p = o;
    r->img.len = (size_t)sectors * 512u;
    r->hfs.dr_al_blk_siz = ch_rd32(m + 20);
    r->hfs.ab_base = (uint64_t)ch_rd16(m + 28) * 512u;
    for (i = 0; i < 6; i++)
        ext[i] = ch_rd16(m + 150 + 2 * i);
    ch_hfs_read_fork_buf(&r->hfs, &r->img, ext, ch_rd32(m + 146), &r->ct);
    r->n = ch_hfs_parse_catalog(r->ct.p, r->ct.len, &r->file);
}

static void reader_close(reader *r)
{
    ch_hfs_free_catalog(r->file, r->n);
    ch_buf_free(&r->ct);
}

/* The data record of a file in the catalog copy. */
static const uint8_t *record_of(const reader *r, const ch_hfs_file *f)
{
    return r->ct.p + (size_t)f->leaf_node * 512u + f->data_off;
}

/* Every leaf record is after the one before it, in the order HFS compares names. */
static int strictly_ordered(const reader *r)
{
    uint32_t node = ch_rd32(r->ct.p + 24);
    const uint8_t *prev = NULL;

    while (node != 0u) {
        const uint8_t *n = r->ct.p + (size_t)node * 512u;
        uint32_t i, num = ch_rd16(n + 10);
        for (i = 0; i < num; i++) {
            const uint8_t *k = n + ch_rd16(n + 510 - 2 * i);
            if (prev != NULL) {
                uint32_t a = ch_rd32(prev + 2), b = ch_rd32(k + 2);
                if (a > b || (a == b && hfs_name_compare(prev + 7, prev[6], k + 7, k[6]) >= 0))
                    return 0;
            }
            prev = k;
        }
        node = ch_rd32(n);
    }
    return 1;
}

static int same_content(const pfs_item *it, const ch_buf *b)
{
    uint32_t i;

    if (b->len != it->size)
        return 0;
    for (i = 0; i < it->size; i++)
        if (b->p[i] != pfs_content(it, i))
            return 0;
    return 1;
}

/* "Vol:Folder:..." of the folder that holds item i (ASCII folder names). */
static void folder_path(const pfs_tree *t, const char *volume, int parent, char *out, size_t room)
{
    if (parent < 0) {
        snprintf(out, room, "%s:", volume);
        return;
    }
    folder_path(t, volume, t->item[parent].parent, out, room);
    snprintf(out + strlen(out), room - strlen(out), "%s:", t->item[parent].name);
}

/* The catalog file whose path is "Vol:..." + tail, or NULL. */
static const ch_hfs_file *by_path(const reader *r, const char *tail)
{
    size_t i;

    for (i = 0; i < r->n; i++) {
        const char *p = strchr(r->file[i].path, ':');
        if (p != NULL && strcmp(p + 1, tail) == 0)
            return &r->file[i];
    }
    return NULL;
}

/* Every source file is there exactly once, byte for byte, in its folder. */
static void check_contents(const pfs_tree *t, reader *r, const char *volume)
{
    uint8_t *used = (uint8_t *)ch_xmalloc(r->n + 1u);
    ch_buf *data = (ch_buf *)ch_xmalloc((r->n + 1u) * sizeof *data);
    size_t i, k, expected = 0;

    memset(used, 0, r->n + 1u);
    for (k = 0; k < r->n; k++)
        ch_hfs_read_fork_buf(&r->hfs, &r->img, r->file[k].d_exts, r->file[k].d_lg_len, &data[k]);
    for (i = 0; i < t->n; i++) {
        const pfs_item *it = &t->item[i];
        char path[300];
        int found = 0;

        if ((it->flags & PFS_F_DIR) != 0u || it->data == t->sidecar)
            continue;
        expected++;
        folder_path(t, volume, it->parent, path, sizeof path);
        for (k = 0; k < r->n && !found; k++) {
            const char *p = r->file[k].path;
            if (used[k] || strncmp(p, path, strlen(path)) != 0 || strchr(p + strlen(path), ':') != NULL ||
                !same_content(it, &data[k]))
                continue;
            used[k] = 1;
            found = 1;
        }
        if (!found && gFailures < 60)
            printf("  missing: %s%s\n", path, it->name);
        CHECK(found);
    }
    CHECK(r->n == expected + 1u); /* and the volume's own "Icon\r" */
    for (k = 0; k < r->n; k++)
        ch_buf_free(&data[k]);
    free(data);
    free(used);
}

static void write_file(const char *dir, const char *name, const char *suffix, const uint8_t *p, size_t n)
{
    char path[600];

    snprintf(path, sizeof path, "%s/%s%s", dir, name, suffix);
    CHECK(ch_write_file(path, p, n) == 0);
}

/* 1997-08-04 14:30:00 as a Mac date. */
static uint32_t pcv_date_1997(void)
{
    /* days from 1904-01-01: 93 years, 24 leap days (1904..1996), then 216 days of 1997 */
    return (93u * 365u + 24u + 215u) * 86400u + 52200u;
}

/* A free allocation block, and nothing in the old start block fields (Apple's fsck_hfs wants them 0). */
static void check_records(const reader *r, const uint8_t *o)
{
    size_t i;

    CHECK(ch_rd16(o + 1024 + 34) >= 1u);
    for (i = 0; i < r->n; i++) {
        const uint8_t *rec = record_of(r, &r->file[i]);
        CHECK(ch_rd16(rec + 24) == 0u && ch_rd16(rec + 34) == 0u);
    }
}

/* ---- the sample on every kind ------------------------------------------------------------------------ */

static void random_reads(pcv_volume *v, const uint8_t *all, uint32_t sectors, uint32_t tries)
{
    uint8_t *buf = (uint8_t *)ch_xmalloc(200u * 512u);
    uint32_t i, ok = 1;

    for (i = 0; i < tries; i++) {
        uint32_t at = rnd(sectors), n = 1u + rnd(rnd(4) == 0u ? 200u : 8u);
        if (n > sectors - at)
            n = sectors - at;
        if (pcv_read(v, at, n, buf) != PCV_OK || memcmp(buf, all + (size_t)at * 512u, (size_t)n * 512u) != 0)
            ok = 0;
    }
    CHECK(ok);
    free(buf);
}

static void test_sample(uint8_t *img, const char *out_dir)
{
    static pfs_tree t;
    static pfs_layout l;
    int k;

    pfs_sample(&t);
    for (k = 0; k < PFS_KINDS; k++) {
        static const char *const label[PFS_KINDS] = { "SAMPLE12", "SAMPLE16", "SAMPLE32", "SAMPLEISO", "SampleCD",
                                                      "MultiCD" };
        uint32_t bytes = pfs_make(img, (enum pfs_kind)k, &t, &l), sectors, errors, again, i;
        test_dev d;
        test_mem m = { 0, 0, 0 };
        pcv_volume *v = NULL, *w = NULL;
        pcv_info in;
        uint8_t *o, *o2, one[1024];
        reader r;
        const ch_hfs_file *f;
        int iso = k >= PFS_ISO, plain = k == PFS_ISO;

        gWhere = pfs_kind_name[k];
        CHECK(bytes != 0u);
        test_dev_init(&d, img, bytes, iso ? 2048u : 512u);
        CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
        if (v == NULL)
            continue;
        pcv_get_info(v, &in);
        CHECK(in.kind == (uint32_t)(k == PFS_FAT12 ? PCV_KIND_FAT12 : k == PFS_FAT16 ? PCV_KIND_FAT16
                                    : k == PFS_FAT32 ? PCV_KIND_FAT32 : k == PFS_ISO ? PCV_KIND_ISO9660
                                                                                     : PCV_KIND_JOLIET));
        CHECK(in.damaged == 0u && in.skipped_large == 0u && in.folders == 5u);
        CHECK(in.files == 140u);
        CHECK(in.name_len == strlen(label[k]) && memcmp(in.name, label[k], in.name_len) == 0);
        o = dump(v, &sectors, &errors);
        CHECK(errors == 0u);
        CHECK(check_clean(o, sectors));
        if (out_dir != NULL) {
            write_file(out_dir, pfs_kind_name[k], ".img", img, bytes);
            write_file(out_dir, pfs_kind_name[k], ".hfs", o, (size_t)sectors * 512u);
        }
        /* the volume is marked locked, and both Master Directory Blocks agree */
        CHECK((ch_rd16(o + 1024 + 10) & ~0x200u) == 0x8180u); /* 0x200: it has a bad-block file */
        CHECK(memcmp(o + 1024, o + (size_t)(sectors - 2u) * 512u, 512) == 0);
        /* any order of reads, and a second mount, give the same bytes */
        random_reads(v, o, sectors, 1500);
        CHECK(mount(&d, &m, NULL, &w) == PCV_OK);
        o2 = dump(w, &again, &errors);
        CHECK(again == sectors && errors == 0u && memcmp(o, o2, (size_t)sectors * 512u) == 0);
        free(o2);
        pcv_unmount(w);
        CHECK(pcv_read(v, sectors, 1, one) == PCV_E_PARAM && pcv_read(v, sectors - 1u, 2, one) == PCV_E_PARAM);
        CHECK(pcv_read(v, 0xFFFFFFFFu, 2, one) == PCV_E_PARAM);
        CHECK(d.out_of_range == 0u);

        reader_open(&r, o, sectors);
        CHECK(strictly_ordered(&r));
        check_records(&r, o);
        if (!plain) { /* plain ISO 9660 has its own short upper-case names */
            static const char *const names[] = {
                "HELLO.TXT", "readme.txt", "\xC3\x9C" "ber Stra\xC3\x9F" "e.txt", "a-b.txt", "empty.dat",
                "big.bin", "`grave", "{brace", "\xC3\x84pfel", "._orphan", "._readme.txt",
                "Sub Folder:inside.txt", "Sub Folder:Deeper:Deepest:bottom.bin", "Many:file000.dat",
                "Many:file119.dat"
            };
            size_t n;
            check_contents(&t, &r, label[k]);
            for (i = 0; i < sizeof names / sizeof names[0]; i++) {
                gWhere = names[i];
                CHECK(by_path(&r, names[i]) != NULL);
            }
            gWhere = pfs_kind_name[k];
            /* shortened names: 31 bytes, "#" and four hex digits, extension kept, the same on every kind */
            for (n = 0; n < r.n; n++) {
                const char *s = r.file[n].name;
                if (strncmp(s, "A long file name", 16) == 0)
                    CHECK(strlen(s) == 31u && strchr(s, '#') != NULL && strcmp(s + 26, ".jpeg") == 0);
            }
            f = by_path(&r, "HELLO.TXT");
            if (f != NULL) {
                const uint8_t *rec = record_of(&r, f);
                ch_buf res;
                CHECK(memcmp(rec + 4, "TEXTMSWD", 8) == 0 && f->r_lg_len == 700u);
                ch_hfs_read_fork_buf(&r.hfs, &r.img, f->r_exts, f->r_lg_len, &res);
                for (i = 0; i < res.len && res.p[i] == pfs_byte(200, i); i++)
                    ;
                CHECK(res.len == 700u && i == 700u);
                ch_buf_free(&res);
            }
            f = by_path(&r, "readme.txt");
            if (f != NULL) { /* a "._" file that is not AppleDouble stays a file of its own */
                const uint8_t *rec = record_of(&r, f);
                CHECK(memcmp(rec + 4, "TEXTCpVw", 8) == 0 && f->r_lg_len == 0u);
                CHECK((rec[2] & 1u) == 0u);
            }
            f = by_path(&r, "big.bin");
            if (f != NULL)
                CHECK(memcmp(record_of(&r, f) + 4, "????????", 8) == 0);
            f = by_path(&r, "secret.txt");
            if (f != NULL)
                CHECK((ch_rd16(record_of(&r, f) + 12) & 0x4000u) != 0u);
            f = by_path(&r, "HELLO.TXT");
            if (f != NULL) {
                /* FAT: written 1997-08-04 14:30:00; ISO: the same, as recorded (no time zone given) */
                CHECK(ch_rd32(record_of(&r, f) + 48) == pcv_date_1997());
                CHECK(ch_rd32(record_of(&r, f) + 44) ==
                      (iso ? pcv_date_1997() : pcv_date_1997() - 444u * 86400u - 9000u));
            }
        }
        reader_close(&r);
        free(o);
        pcv_unmount(v);
        CHECK(m.live == 0u);
    }
}

/* ---- probing ----------------------------------------------------------------------------------------- */

static int probe(const uint8_t *img, uint32_t bytes, uint32_t bs, uint32_t *kind)
{
    test_dev d;
    test_mem m = { 0, 0, 0 };
    pcv_device dev;
    pcv_allocator al;
    int r;

    test_dev_init(&d, img, bytes, bs);
    test_device(&d, &dev);
    al.ctx = &m;
    al.alloc = mem_alloc;
    al.free = mem_free;
    r = pcv_probe(&dev, &al, kind);
    CHECK(m.live == 0u && d.out_of_range == 0u);
    return r;
}

static void test_probe(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    uint32_t bytes, kind, bs;
    int k;

    gWhere = "probe";
    /* partition tables without a file system, and Mac disks: not ours */
    for (k = 0; k < PCD_KINDS; k++) {
        pcd_build(img, (enum PcdKind)k);
        CHECK(probe(img, PCD_SECTORS * PCD_SECTOR, 512, &kind) == PCV_E_NOT_PC);
    }
    memset(img, 0, 1u << 20);
    CHECK(probe(img, 1u << 20, 512, &kind) == PCV_E_NOT_PC);
    CHECK(probe(img, 0, 512, &kind) == PCV_E_NOT_PC);
    CHECK(probe(img, 512, 512, &kind) == PCV_E_NOT_PC);
    pfs_sample(&t);
    bytes = pfs_make(img, PFS_FAT16, &t, &l);
    CHECK(probe(img, bytes, 512, &kind) == PCV_OK && kind == PCV_KIND_FAT16);
    img[1024] = 'B'; /* a Mac volume wins over a PC one */
    img[1025] = 'D';
    img[1024 + 22] = 2;
    CHECK(probe(img, bytes, 512, &kind) == PCV_E_NOT_PC);
    /* every block size a device may have */
    for (bs = 512; bs <= 4096; bs *= 2) {
        for (k = PFS_FAT16; k <= PFS_JOLIET; k += PFS_JOLIET - PFS_FAT16) {
            test_dev d;
            test_mem m = { 0, 0, 0 };
            pcv_volume *v = NULL;
            uint32_t sectors, errors;
            uint8_t *o;

            bytes = pfs_make(img, (enum pfs_kind)k, &t, &l);
            bytes = (bytes + 4095u) / 4096u * 4096u;
            test_dev_init(&d, img, bytes, bs);
            CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
            if (v != NULL) {
                o = dump(v, &sectors, &errors);
                CHECK(errors == 0u && check_clean(o, sectors) && d.out_of_range == 0u);
                free(o);
                pcv_unmount(v);
            }
            CHECK(m.live == 0u);
        }
    }
}

/* ---- options and limits ------------------------------------------------------------------------------ */

static void test_options(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    test_dev d;
    test_mem m = { 0, 0, 0 };
    pcv_volume *v = NULL;
    pcv_options opt;
    pcv_info in;
    uint32_t bytes, sectors, errors, items;
    uint8_t *o;
    reader r;

    gWhere = "options";
    pfs_sample(&t);
    bytes = pfs_make(img, PFS_JOLIET, &t, &l);
    test_dev_init(&d, img, bytes, 2048);
    CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
    pcv_get_info(v, &in);
    items = in.files + in.folders;
    pcv_unmount(v);
    memset(&opt, 0, sizeof opt);
    opt.max_items = items;
    CHECK(mount(&d, &m, &opt, &v) == PCV_OK);
    pcv_unmount(v);
    opt.max_items = items - 1u; /* never shown in part */
    CHECK(mount(&d, &m, &opt, &v) == PCV_E_TOO_MANY && v == NULL);
    opt.max_items = 3;
    CHECK(mount(&d, &m, &opt, &v) == PCV_E_TOO_MANY);
    opt.max_items = PCV_HARD_MAX_ITEMS + 1;
    CHECK(mount(&d, &m, &opt, &v) == PCV_E_PARAM);
    memset(&opt, 0, sizeof opt);
    opt.code_page = 850;
    CHECK(mount(&d, &m, &opt, &v) == PCV_E_PARAM);
    CHECK(m.live == 0u);
    /* ISO dates with a zone: recorded at GMT+2, shown for a Mac at GMT-5 */
    memset(&opt, 0, sizeof opt);
    opt.has_tz = 1;
    opt.tz_minutes = -300;
    CHECK(mount(&d, &m, &opt, &v) == PCV_OK);
    o = dump(v, &sectors, &errors);
    reader_open(&r, o, sectors);
    CHECK(by_path(&r, "HELLO.TXT") != NULL &&
          ch_rd32(record_of(&r, by_path(&r, "HELLO.TXT")) + 48) == pcv_date_1997() - 7u * 3600u);
    reader_close(&r);
    free(o);
    pcv_unmount(v);

    /* short names by code page: byte 0x9C is a pound sign in 437 and an oe ligature in 1252 */
    gWhere = "codepage";
    bytes = pfs_make(img, PFS_FAT16, &t, &l);
    memcpy(img + l.entry_offset[0], "X\x9C      TXT", 11);
    img[l.entry_offset[0] + 12] = 0;
    for (items = 437; items <= 1252; items += 1252 - 437) {
        memset(&opt, 0, sizeof opt);
        opt.code_page = items;
        test_dev_init(&d, img, bytes, 512);
        CHECK(mount(&d, &m, &opt, &v) == PCV_OK);
        o = dump(v, &sectors, &errors);
        reader_open(&r, o, sectors);
        /* the long-name checksum no longer matches, so the 8.3 name is used */
        CHECK(by_path(&r, items == 437u ? "X\xC2\xA3.TXT" : "X\xC5\x93.TXT") != NULL);
        reader_close(&r);
        free(o);
        pcv_unmount(v);
    }
    CHECK(m.live == 0u);
}

/* ---- big files, large clusters, large allocation blocks ---------------------------------------------- */

static void test_large_files(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    pfs_fat_opt f = { 16, 32, 140000, 1, "BIG", 0 };
    test_dev d;
    test_mem m = { 0, 0, 0 };
    pcv_volume *v = NULL;
    pcv_info in;
    uint32_t bytes, sectors, errors;
    uint8_t *o;
    reader r;

    /* 40 MB of files: allocation blocks larger than a sector; a broken-up chain */
    gWhere = "largefiles";
    t.n = 0;
    pfs_add(&t, -1, "one.bin", 20u << 20, 0);
    pfs_add(&t, -1, "two.bin", (20u << 20) + 12345u, 0);
    pfs_add(&t, -1, "three.bin", 1, 0);
    f.stride = 1;
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    CHECK(bytes != 0u);
    test_dev_init(&d, img, bytes, 512);
    CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
    if (v != NULL) {
        pcv_get_info(v, &in);
        CHECK(in.alloc_block > 512u);
        o = dump(v, &sectors, &errors);
        CHECK(errors == 0u && check_clean(o, sectors));
        random_reads(v, o, sectors, 2000);
        reader_open(&r, o, sectors);
        check_contents(&t, &r, "BIG");
        reader_close(&r);
        free(o);
        pcv_unmount(v);
    }

    /* files over 2 GB - 1 are left out and counted. FAT32 with 32 KB clusters on a disk that only claims
     * its size */
    gWhere = "over2gb-fat";
    t.n = 0;
    pfs_add(&t, -1, "huge.bin", 100, 0);
    pfs_add(&t, -1, "small.bin", 100, 0);
    f.type = 32;
    f.spc = 1;
    f.sectors = 68000;
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    img[13] = 64;
    pfs_le32(img + 32, 68000u + 66000u * 63u);
    pfs_le32(img + l.entry_offset[0] + 28, 0x80000000u);
    test_dev_init(&d, img, bytes, 512);
    d.blocks = 68000u + 66000u * 63u;
    CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
    if (v != NULL) {
        pcv_get_info(v, &in);
        CHECK(in.skipped_large == 1u && in.files == 1u);
        o = dump(v, &sectors, &errors);
        CHECK(check_clean(o, sectors) && d.out_of_range == 0u);
        free(o);
        pcv_unmount(v);
    }
    /* just under the limit: listed, and its last sector is readable */
    pfs_le32(img + l.entry_offset[0] + 28, 0x7FFFFFFFu);
    CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
    if (v != NULL) {
        uint8_t s[512];
        pcv_get_info(v, &in);
        CHECK(in.skipped_large == 0u && in.files == 2u && in.alloc_block > 32768u);
        CHECK(pcv_read(v, 0, 1, s) == PCV_OK);
        /* the chain is one cluster long: reading past it is an I/O error, the start still reads */
        CHECK(in.sectors > 4000000u && pcv_read(v, in.sectors - 4000u, 1, s) != PCV_E_PARAM);
        CHECK(d.out_of_range == 0u);
        pcv_unmount(v);
    }

    gWhere = "over2gb-iso";
    {
        pfs_iso_opt io = { 1, 0, "HUGE" };
        bytes = pfs_build_iso(img, PFS_IMAGE_MAX, &io, t.item, t.n, &l);
        pfs_le32(img + 16 * 2048 + 80, 0x200000u);
        pfs_le32(img + l.entry_offset[0] + 10, 0x80000000u);
        test_dev_init(&d, img, bytes, 2048);
        d.blocks = 0x200000u;
        CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
        if (v != NULL) {
            pcv_get_info(v, &in);
            CHECK(in.skipped_large == 1u && in.files == 1u);
            pcv_unmount(v);
        }
    }
    CHECK(m.live == 0u);
}

/* ---- damaged volumes --------------------------------------------------------------------------------- */

/* hfscheck straight through pcv_read: it reads the parts it needs, however large the volume claims to be. */
static int volume_read(void *ctx, uint64_t off, void *dst, size_t n)
{
    pcv_volume *v = (pcv_volume *)ctx;
    uint8_t s[512], *out = (uint8_t *)dst;

    while (n > 0u) {
        size_t skip = (size_t)(off % 512u), part = 512u - skip < n ? 512u - skip : n;
        if (pcv_read(v, (uint32_t)(off / 512u), 1, s) != PCV_OK)
            memset(s, 0, sizeof s); /* file data of a damaged source; the structures never fail */
        memcpy(out, s + skip, part);
        out += part;
        off += part;
        n -= part;
    }
    return 0;
}

static int check_mounted(pcv_volume *v)
{
    ch_hfs_check r;
    pcv_info in;
    size_t total, i;

    pcv_get_info(v, &in);
    if (ch_hfs_check_reader(volume_read, v, (uint64_t)in.sectors * 512u, &r) != 0) {
        printf("  hfscheck [%s]: %s\n", gWhere, r.error);
        return 0;
    }
    total = ch_hfs_check_total(&r);
    for (i = 0; i < r.n_problems && i < 5u && gFailures < 60; i++)
        printf("  [%s] %s: %s\n", gWhere, r.problems[i].code, r.problems[i].text);
    ch_hfs_check_free(&r);
    return total == 0u;
}

/* Mounts a damaged image. When it mounts, the volume must still be a sound one, and every sector is read
 * (of a volume that claims to be large: a sample of them). */
static int try_image(const uint8_t *img, uint32_t bytes, uint32_t bs, pcv_info *in, uint32_t *errors)
{
    test_dev d;
    test_mem m = { 0, 0, 0 };
    pcv_volume *v = NULL;
    int r;

    memset(in, 0, sizeof *in);
    *errors = 0;
    test_dev_init(&d, img, bytes, bs);
    r = mount(&d, &m, NULL, &v);
    if (r == PCV_OK) {
        uint32_t sectors;
        pcv_get_info(v, in);
        CHECK(check_mounted(v));
        sectors = in->sectors;
        if (sectors < 100000u) {
            uint8_t *o = dump(v, &sectors, errors);
            free(o);
        } else {
            uint8_t one[512];
            uint32_t i;
            for (i = 0; i < 3000u; i++)
                if (pcv_read(v, rnd(sectors), 1, one) != PCV_OK)
                    (*errors)++;
        }
        pcv_unmount(v);
    }
    CHECK(m.live == 0u);
    CHECK(d.out_of_range == 0u);
    CHECK(d.reads < 3000000u);
    return r;
}

static void test_damaged(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    pcv_info in;
    uint32_t errors, bytes;
    int k, dk, r;
    char where[64];

    pfs_sample(&t);
    for (k = PFS_FAT12; k <= PFS_FAT32; k++)
        for (dk = 0; dk < PFS_DAMAGE_KINDS; dk++) {
            snprintf(where, sizeof where, "%s/%s", pfs_kind_name[k], pfs_damage_name[dk]);
            gWhere = where;
            pfs_make(img, (enum pfs_kind)k, &t, &l);
            bytes = pfs_damage_fat(img, (enum pfs_damage_kind)dk, &t, &l);
            r = try_image(img, bytes, 512, &in, &errors);
            switch (dk) {
            case PFS_LOOP:
                CHECK(r == PCV_OK && errors > 0u && in.damaged == 1u);
                break;
            case PFS_SHORT:
                CHECK(r == PCV_OK && errors > 0u);
                break;
            case PFS_LONG:
            case PFS_CROSS:
                CHECK(r == PCV_OK && errors == 0u && in.damaged == 0u);
                break;
            case PFS_SIZE:
                CHECK(r == PCV_OK && in.damaged == 2u && errors > 0u);
                break;
            case PFS_DIRLOOP:
                CHECK(r == PCV_OK && in.damaged == 1u && in.folders == 3u);
                break;
            case PFS_OUTSIDE:
                CHECK(r == PCV_OK && in.damaged == 1u && errors == 0u);
                break;
            case PFS_DIRCHAIN:
                CHECK(r == PCV_OK && in.damaged == 1u);
                break;
            case PFS_LFNSUM:
                CHECK(r == PCV_OK && errors == 0u);
                break;
            case PFS_BPB_BPS:
            case PFS_BPB_SPC:
            case PFS_BPB_FATS:
                CHECK(r == PCV_E_NOT_PC);
                break;
            case PFS_BPB_HUGE:
                CHECK(r != PCV_OK);
                break;
            case PFS_BPB_FATSZ:
                CHECK(r == PCV_E_DAMAGED);
                break;
            case PFS_BPB_ROOT: /* a larger root folder that still fits is not detectable */
                CHECK(r == PCV_E_DAMAGED || (k == PFS_FAT16 && r == PCV_OK));
                break;
            case PFS_TRUNCATED:
                CHECK(r == PCV_E_DAMAGED || (r == PCV_OK && (errors > 0u || in.damaged > 0u)));
                break;
            default:
                break;
            }
        }

    /* ISO: l.entry_offset is the Joliet record of an item */
    for (dk = 0; dk < 8; dk++) {
        uint32_t big, sub, rec;
        pfs_make(img, PFS_JOLIET, &t, &l);
        bytes = l.bytes;
        big = l.entry_offset[pfs_find(&t, "big.bin")];
        sub = l.entry_offset[pfs_find(&t, "Deeper")];
        rec = l.entry_offset[pfs_find(&t, "secret.txt")];
        snprintf(where, sizeof where, "iso/%d", dk);
        gWhere = where;
        switch (dk) {
        case 0: /* a folder that is the root */
            pfs_le32(img + sub + 2, l.root_record / 2048u);
            break;
        case 1: /* a record shorter than a record can be */
            img[rec] = 20;
            break;
        case 2: /* a name longer than its record */
            img[rec + 32] = 250;
            break;
        case 3: /* data outside the volume */
            pfs_le32(img + big + 2, 0x00FFFFFFu);
            break;
        case 4: /* a Joliet name of odd length */
            img[rec + 32] = (uint8_t)(img[rec + 32] - 1);
            break;
        case 5: /* a last extent that never comes */
            img[rec + 25] |= 0x80;
            break;
        case 6: /* a block size that is not 2048 */
            pfs_le16(img + 16 * 2048 + 128, 512);
            break;
        default: /* the image ends early */
            bytes = l.bytes / 2u / 2048u * 2048u;
            break;
        }
        r = try_image(img, bytes, 2048, &in, &errors);
        if (dk == 0)
            CHECK(r == PCV_OK && in.damaged == 1u);
        else if (dk == 6)
            CHECK(r == PCV_E_UNSUPPORTED);
        else if (dk == 7)
            CHECK(r == PCV_E_DAMAGED || (r == PCV_OK && in.damaged > 0u));
        else if (dk == 5)
            CHECK(r == PCV_OK);
        else
            CHECK(r == PCV_OK && in.damaged >= 1u);
    }

    gWhere = "iso/extents";
    {
        pfs_make(img, PFS_JOLIET_MULTI, &t, &l);
        img[l.entry_offset[pfs_find(&t, "secret.txt")] + 25] |= 0x80; /* one record claims that more follows */
        r = try_image(img, l.bytes, 2048, &in, &errors);
        CHECK(r == PCV_OK && in.damaged == 1u && in.files == 139u);
    }

    /* folders nested past the limit: the tree ends in an empty folder, nothing recurses */
    gWhere = "deep";
    t.n = 0;
    {
        int parent = -1, i;
        pfs_fat_opt f = { 16, 1, 8000, 1, NULL, 0 };
        for (i = 0; i < 80; i++)
            parent = pfs_add(&t, parent, "d", 0, PFS_F_DIR);
        bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
        r = try_image(img, bytes, 512, &in, &errors);
        CHECK(r == PCV_OK && in.damaged == 0u && in.too_deep == 1u && in.folders == 65u);
    }
}

/* ---- failing reads and failing allocations ----------------------------------------------------------- */

static void test_failures(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    int k;

    pfs_sample(&t);
    for (k = 0; k < PFS_KINDS; k++) { /* every kind: ISO and Joliet too */
        uint32_t bytes = pfs_make(img, (enum pfs_kind)k, &t, &l), n;
        int done = 0;

        gWhere = "alloc-fails";
        for (n = 1; n < 400u && !done; n++) {
            test_dev d;
            test_mem m = { 0, 0, 0 };
            pcv_volume *v = NULL;
            int r;
            test_dev_init(&d, img, bytes, 512);
            m.fail_at = n;
            r = mount(&d, &m, NULL, &v);
            CHECK(r == PCV_OK || r == PCV_E_MEMORY);
            if (r == PCV_OK) {
                pcv_unmount(v);
                done = 1;
            }
            CHECK(m.live == 0u);
        }
        CHECK(done);
        gWhere = "read-fails";
        done = 0;
        for (n = 1; n < 3000u && !done; n++) {
            test_dev d;
            test_mem m = { 0, 0, 0 };
            pcv_volume *v = NULL;
            int r;
            test_dev_init(&d, img, bytes, 512);
            d.fail_at = n;
            r = mount(&d, &m, NULL, &v);
            if (r == PCV_OK) {
                pcv_info in;
                pcv_get_info(v, &in);
                done = in.damaged == 0u && d.reads < n;
                pcv_unmount(v);
            }
            CHECK(m.live == 0u && d.out_of_range == 0u);
        }
        CHECK(done);
    }
}

/* ---- random damage ----------------------------------------------------------------------------------- */

static void test_fuzz(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    const char *env = getenv("PCV_FUZZ_SECONDS");
    time_t end = time(NULL) + (env != NULL ? atoi(env) : 8);
    uint32_t rounds = 0, mounted = 0, max_rounds = 20000;
    uint8_t *clean = (uint8_t *)ch_xmalloc(PFS_IMAGE_MAX);
    int k;
    char where[64];

    pfs_sample(&t);
    rnd_state = 0x51A7C0DEu;
    for (k = 0; k < PFS_KINDS; k++) {
        uint32_t bytes = pfs_make(clean, (enum pfs_kind)k, &t, &l), meta, i;
        time_t kind_end = time(NULL) + (end - time(NULL)) / (PFS_KINDS - k);

        /* the area with the structures: FATs and folders, or descriptors and directories */
        if (k <= PFS_FAT32) {
            meta = l.data_offset + 64u * l.spc * 512u;
        } else {
            meta = 0xFFFFFFFFu;
            for (i = 0; i < t.n; i++)
                if ((t.item[i].flags & PFS_F_DIR) == 0u && t.item[i].size != 0u && l.extent[i] * 2048u < meta)
                    meta = l.extent[i] * 2048u;
        }
        if (meta > bytes)
            meta = bytes;
        memcpy(img, clean, bytes);
        for (i = 0; i < max_rounds / PFS_KINDS; i++) {
            uint32_t n = 1u + rnd(rnd(3) == 0u ? 40u : 4u), j, at[41], errors;
            pcv_info in;

            if ((i & 15u) == 0u && time(NULL) > kind_end)
                break;
            for (j = 0; j < n; j++) {
                uint32_t where_to = rnd(4);
                if (k <= PFS_FAT32)
                    at[j] = where_to == 0u ? rnd(64) : where_to == 1u ? l.fat_offset + rnd(2048) : rnd(meta);
                else
                    at[j] = where_to == 0u ? 16u * 2048u + rnd(3u * 2048u) : rnd(meta - 32768u) + 32768u;
                if (at[j] >= bytes)
                    at[j] = 0;
                img[at[j]] = (uint8_t)(rnd(3) == 0u ? 0xFF : rnd(256));
            }
            snprintf(where, sizeof where, "fuzz %s round %lu", pfs_kind_name[k], (unsigned long)i);
            gWhere = where;
            if (try_image(img, bytes, k >= PFS_ISO ? 2048u : 512u, &in, &errors) == PCV_OK)
                mounted++;
            rounds++;
            for (j = 0; j < n; j++)
                img[at[j]] = clean[at[j]];
            if (gFailures > 20)
                break;
        }
    }
    free(clean);
    printf("fuzz: %lu damaged images, %lu mounted and checked\n", (unsigned long)rounds, (unsigned long)mounted);
    CHECK(rounds > 50u);
}

/* ---- memory per file --------------------------------------------------------------------------------- */

/* The Finder of D11E4 draws a volume of less than 2 MB as a floppy (TDisk::IsFloppy, by the capacity: allocation
 * blocks times their size). A disk of 2 MB or more must not be drawn so only because it holds little. */
static void test_size_for_icon(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static const struct { uint32_t type, sectors, claimed, big; } k[] = {
        { 16, 16384, 16384, 1 }, /* a partition of a hard disk */
        { 12, 2880, 2880, 0 },   /* a floppy disk */
        { 12, 2880, 4096, 1 },   /* 2 MB, the Finder's limit */
        { 12, 2880, 4095, 0 },
    };
    uint32_t i;

    gWhere = "icon size";
    t.n = 0;
    pfs_add(&t, -1, "one.txt", 100, 0);
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        pfs_fat_opt f = { 0, 1, 0, 1, "SIZE", 0 };
        test_dev d;
        test_mem m = { 0, 0, 0 };
        pcv_volume *v = NULL;
        uint32_t bytes, sectors, errors, capacity;
        uint8_t *o;

        f.type = k[i].type;
        f.sectors = k[i].sectors;
        bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
        CHECK(bytes != 0u);
        test_dev_init(&d, img, bytes, 512);
        d.blocks = k[i].claimed;
        CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
        if (v == NULL)
            continue;
        o = dump(v, &sectors, &errors);
        CHECK(errors == 0u && check_clean(o, sectors));
        /* nothing is available but the last block (fsck_hfs wants that one free): the rest is the bad-block
         * file's, which needs the "spared blocks" bit */
        CHECK(ch_rd16(o + 1024 + 34) == 1u && ch_rd16(o + 1024 + 10) == 0x8380u);
        {
            const uint8_t *xt = o + 512u * ch_rd16(o + 1024 + 28), *leaf = xt + 512;
            uint32_t n_al = ch_rd16(o + 1024 + 18);
            const uint8_t *bm = o + 3u * 512u;

            CHECK(ch_rd16(xt + 14) == 1u && ch_rd32(xt + 20) == 1u && leaf[8] == 0xFFu && leaf[14] == 7u);
            CHECK(ch_rd32(leaf + 16) == 5u && (uint32_t)(ch_rd16(leaf + 22) + ch_rd16(leaf + 24)) == n_al - 1u);
            CHECK((bm[(n_al - 2u) / 8u] & (0x80u >> ((n_al - 2u) % 8u))) != 0u);
            CHECK((bm[(n_al - 1u) / 8u] & (0x80u >> ((n_al - 1u) % 8u))) == 0u);
        }
        capacity = ch_rd16(o + 1024 + 18) * ch_rd32(o + 1024 + 20);
        CHECK((capacity >= 0x200000u) == (k[i].big != 0u));
        /* Apple's fsck.hfs wants a bitmap with room for as many blocks as the whole volume could hold */
        CHECK(ch_rd16(o + 1024 + 28) >= 3u + (sectors / (ch_rd32(o + 1024 + 20) / 512u) + 4095u) / 4096u);
        free(o);
        pcv_unmount(v);
        CHECK(m.live == 0u);
    }
}

/* fsck_hfs also refuses a volume that has more than 65535 blocks' worth of sectors in all. Contents that would
 * just fit 16-bit block numbers with 512-byte blocks therefore get larger blocks. */
static void test_block_count_limit(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    uint32_t sectors_in_file;

    gWhere = "block count limit";
    for (sectors_in_file = 65400; sectors_in_file <= 65540; sectors_in_file += 7) {
        pfs_fat_opt f = { 16, 32, 140000, 1, "EDGE", 0 };
        test_dev d;
        test_mem m = { 0, 0, 0 };
        pcv_volume *v = NULL;
        uint32_t bytes;
        uint8_t mdb[512];

        t.n = 0;
        pfs_add(&t, -1, "one.bin", sectors_in_file * 512u, 0);
        bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
        CHECK(bytes != 0u);
        test_dev_init(&d, img, bytes, 512);
        CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
        if (v == NULL)
            continue;
        CHECK(pcv_read(v, 2, 1, mdb) == PCV_OK);
        {
            pcv_info in;
            pcv_get_info(v, &in);
            CHECK(in.sectors / (ch_rd32(mdb + 20) / 512u) <= 65535u);
        }
        pcv_unmount(v);
    }
}

static void test_memory(int flat)
{
    static pfs_tree *t;
    static pfs_layout l;
    static char names[PFS_MAX_ITEMS][32];
    static const uint32_t counts[3] = { 1000, 5000, 20000 };
    uint8_t *img = (uint8_t *)ch_xmalloc(160000u * 512u);
    pfs_item *item = (pfs_item *)ch_xmalloc(PFS_MAX_ITEMS * sizeof *item);
    pfs_fat_opt f = { 32, 1, 160000, 1, "MANY", 0 };
    int c;

    (void)t;
    gWhere = "memory";
    for (c = 0; c < 3; c++) {
        uint32_t files = counts[c], folders = flat ? 1u : files / 100u, per = (files - folders) / folders, n = 0, i, j, bytes;
        uint32_t made = 0, sectors, errors;
        test_dev d;
        test_mem m = { 0, 0, 0 };
        pcv_volume *v = NULL;
        pcv_options opt;
        pcv_info in;
        uint8_t *o;

        for (i = 0; i < folders; i++) {
            int parent = (int)n;
            snprintf(names[n], 32, "Folder %04lu", (unsigned long)i);
            item[n].parent = -1;
            item[n].name = names[n];
            item[n].size = 0;
            item[n].seed = n;
            item[n].data = NULL;
            item[n].flags = PFS_F_DIR;
            n++;
            for (j = 0; j < per || (i == folders - 1u && made + folders < files); j++, made++) {
                snprintf(names[n], 32, "Report number %05lu.txt", (unsigned long)made);
                item[n].parent = parent;
                item[n].name = names[n];
                item[n].size = 100;
                item[n].seed = n;
                item[n].data = NULL;
                item[n].flags = 0;
                n++;
            }
        }
        CHECK(n == files);
        bytes = pfs_build_fat(img, &f, item, n, &l);
        CHECK(bytes != 0u);
        test_dev_init(&d, img, bytes, 512);
        memset(&opt, 0, sizeof opt);
        opt.max_items = 20000;
        CHECK(mount(&d, &m, &opt, &v) == PCV_OK);
        if (v == NULL)
            continue;
        pcv_get_info(v, &in);
        printf("memory: %5lu items (%s): %lu bytes held (%lu per item), %lu at most during the mount; catalog %lu "
               "nodes, %lu source reads\n",
               (unsigned long)files, flat ? "one folder" : "folders of 100", (unsigned long)in.memory, (unsigned long)(in.memory / files),
               (unsigned long)in.memory_peak, (unsigned long)in.catalog_nodes, (unsigned long)d.reads);
        CHECK(in.files + in.folders == files);
        CHECK(in.memory_peak < files * (flat ? 112u : 80u) + 96u * 1024u + 64u * 512u); /* the FAT cache */
        o = dump(v, &sectors, &errors);
        CHECK(errors == 0u && check_clean(o, sectors));
        random_reads(v, o, sectors, 500);
        CHECK(ch_rd16(o + 1024 + 34) >= 1u);
        if (in.catalog_nodes > 2048u) { /* the first map node: a record of 492 bytes, as real HFS has */
            reader r;
            reader_open(&r, o, sectors);
            CHECK(r.ct.p[512 + 8] == 2u && ch_rd16(r.ct.p + 512 + 510) == 14u && ch_rd16(r.ct.p + 512 + 508) == 506u);
            reader_close(&r);
        }
        free(o);
        pcv_unmount(v);
        CHECK(m.live == 0u);
    }
    free(item);
    free(img);
}

/* ---- the review's findings ----------------------------------------------------------------------------- */

typedef struct {
    test_dev d;
    test_mem m;
    pcv_volume *v;
    pcv_info in;
    uint8_t *o;
    uint32_t sectors, errors;
    reader r;
} vol;

/* Mounts, dumps and opens the image; 0 when it does not mount. */
static int vol_open(vol *w, const uint8_t *img, uint32_t bytes, uint32_t bs)
{
    memset(w, 0, sizeof *w);
    test_dev_init(&w->d, img, bytes, bs);
    if (mount(&w->d, &w->m, NULL, &w->v) != PCV_OK)
        return 0;
    pcv_get_info(w->v, &w->in);
    w->o = dump(w->v, &w->sectors, &w->errors);
    CHECK(check_clean(w->o, w->sectors));
    reader_open(&w->r, w->o, w->sectors);
    return 1;
}

static void vol_close(vol *w)
{
    reader_close(&w->r);
    free(w->o);
    pcv_unmount(w->v);
    CHECK(w->m.live == 0u && w->d.out_of_range == 0u);
}

static uint32_t mac_1980(void)
{
    return (76u * 365u + 19u) * 86400u;
}

static void test_review_fat(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    pfs_fat_opt f = { 32, 1, 20000, 1, "SMALL32", 1 };
    uint32_t bytes, i, date[2];
    const ch_hfs_file *h;

    gWhere = "fat32-few-clusters";
    t.n = 0;
    pfs_add(&t, -1, "HELLO.TXT", 100, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    CHECK(bytes != 0u);
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(w.in.kind == PCV_KIND_FAT32 && w.in.files == 1u && w.errors == 0u);
        vol_close(&w);
    }

    /* a FAT of 2^32 bytes: the size check must not wrap to nothing */
    gWhere = "fatsz-wrap";
    memset(img, 0, 40u * 4096u);
    memcpy(img, "\xEB\x3C\x90MSDOS5.0", 11);
    pfs_le16(img + 11, 4096);
    img[13] = 1;
    pfs_le16(img + 14, 32);
    img[16] = 2;
    img[21] = 0xF8;
    pfs_le32(img + 32, 32u + 2u * 0x100000u + 70000u);
    pfs_le32(img + 36, 0x100000u);
    pfs_le32(img + 44, 2);
    img[510] = 0x55;
    img[511] = 0xAA;
    pfs_le32(img + 32u * 4096u + 8u, 0x0FFFFFFFu);
    test_dev_init(&w.d, img, 40u * 4096u, 512);
    w.d.blocks = (32u + 2u * 0x100000u + 70000u) * 8u;
    memset(&w.m, 0, sizeof w.m);
    w.v = NULL;
    CHECK(mount(&w.d, &w.m, NULL, &w.v) == PCV_OK);
    pcv_unmount(w.v);

    /* the NT lower-case bits apply to accented letters too (0x90: capital E acute in code page 437) */
    gWhere = "lowercase-accent";
    pfs_sample(&t);
    bytes = pfs_make(img, PFS_FAT16, &t, &l);
    memcpy(img + l.entry_offset[0], "CAF\x90    TXT", 11);
    img[l.entry_offset[0] + 12] = 0x18;
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(by_path(&w.r, "caf\xC3\xA9.txt") != NULL);
        vol_close(&w);
    }

    /* invalid dates: month 13, 30 February, 60 seconds: all become 1980-01-01 */
    for (i = 0; i < 3u; i++) {
        static const uint32_t date16[3] = { (17u << 9) | (13u << 5) | 4u, (17u << 9) | (2u << 5) | 30u,
                                            (17u << 9) | (8u << 5) | 4u };
        gWhere = "fat-invalid-date";
        bytes = pfs_make(img, PFS_FAT16, &t, &l);
        pfs_le16(img + l.entry_offset[0] + 24, date16[i]);
        if (i == 2u)
            pfs_le16(img + l.entry_offset[0] + 22, 30u);
        CHECK(vol_open(&w, img, bytes, 512));
        if (w.v != NULL) {
            h = by_path(&w.r, "HELLO.TXT");
            CHECK(h != NULL && ch_rd32(record_of(&w.r, h) + 48) == mac_1980());
            vol_close(&w);
        }
    }

    /* disks without a label date are told apart by their serial number; the same disk keeps its date */
    gWhere = "unlabeled-date";
    f.type = 16;
    f.sectors = 20000;
    f.few = 0;
    f.label = NULL;
    for (i = 0; i < 2u; i++) {
        bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
        pfs_le32(img + 39, 0x12345678u + i);
        CHECK(vol_open(&w, img, bytes, 512));
        date[i] = w.v != NULL ? ch_rd32(w.o + 1024 + 2) : 0u;
        if (w.v != NULL)
            vol_close(&w);
        CHECK(vol_open(&w, img, bytes, 512));
        CHECK(w.v != NULL && ch_rd32(w.o + 1024 + 2) == date[i]);
        if (w.v != NULL)
            vol_close(&w);
    }
    CHECK(date[0] != date[1]);
}

static void test_review_hfs(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    pfs_fat_opt f = { 16, 1, 8000, 1, NULL, 0 };
    uint32_t bytes;
    const ch_hfs_file *h;
    int parent = -1, i;
    static char name[70][16];

    gWhere = "readonly";
    t.n = 0;
    pfs_add(&t, -1, "locked.txt", 10, 0);
    pfs_add(&t, -1, "free.txt", 10, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    img[l.entry_offset[0] + 11] |= 0x01;
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        h = by_path(&w.r, "locked.txt");
        CHECK(h != NULL && (record_of(&w.r, h)[2] & 1u) != 0u);
        h = by_path(&w.r, "free.txt");
        CHECK(h != NULL && (record_of(&w.r, h)[2] & 1u) == 0u);
        check_records(&w.r, w.o);
        vol_close(&w);
    }

    /* 64 levels of folders show their contents; a 65th is shown empty and counted */
    gWhere = "depth";
    for (i = 0; i < 64; i++) {
        snprintf(name[i], 16, "d%02d", i);
        parent = pfs_add(&t, i == 0 ? -1 : parent, name[i], 0, PFS_F_DIR);
    }
    pfs_add(&t, parent, "LEAF.TXT", 10, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(w.in.files == 3u && w.in.folders == 64u && w.in.too_deep == 0u && w.in.damaged == 0u);
        vol_close(&w);
    }
}

static uint32_t id_of(vol *w, const char *path)
{
    const ch_hfs_file *f = by_path(&w->r, path);

    CHECK(f != NULL);
    return f != NULL ? f->cnid : 0u;
}

/* DESIGN 3.5: the ID comes from where the object's data begins, not from its place in the list. */
static void test_review_ids(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    static const char *const path[5] = { "plain.txt", "Sub:other.txt", "empty1", "Sub:empty2", "empty3" };
    pfs_fat_opt f = { 16, 1, 8000, 1, NULL, 0 };
    pfs_iso_opt io = { 1, 0, "IDS" };
    uint32_t bytes, id[2][5], par = 0, i, j, round, other_cluster;
    int sub, pass;

    for (pass = 0; pass < 2; pass++) { /* FAT, then ISO 9660 */
        gWhere = pass ? "ids-iso" : "ids-fat";
        for (round = 0; round < 2u; round++) { /* the second time with one more file, sorted before all */
            t.n = 0;
            if (round == 1u)
                pfs_add(&t, -1, "aaa.txt", 700, 0);
            pfs_add(&t, -1, "plain.txt", 100, 0);
            sub = pfs_add(&t, -1, "Sub", 0, PFS_F_DIR);
            pfs_add(&t, sub, "other.txt", 100, 0);
            pfs_add(&t, -1, "empty1", 0, 0);
            pfs_add(&t, sub, "empty2", 0, 0);
            pfs_add(&t, -1, "empty3", 0, 0);
            bytes = pass ? pfs_build_iso(img, PFS_IMAGE_MAX, &io, t.item, t.n, &l)
                         : pfs_build_fat(img, &f, t.item, t.n, &l);
            CHECK(vol_open(&w, img, bytes, pass ? 2048u : 512u));
            if (w.v == NULL)
                return;
            for (i = 0; i < 5u; i++)
                id[round][i] = id_of(&w, path[i]);
            CHECK(strictly_ordered(&w.r));
            sub = pfs_find(&t, "Sub");
            other_cluster = pass ? l.extent[pfs_find(&t, "other.txt")] : l.first_cluster[pfs_find(&t, "other.txt")];
            CHECK(id[round][0] == 16u + (pass ? l.extent[pfs_find(&t, "plain.txt")]
                                              : l.first_cluster[pfs_find(&t, "plain.txt")]));
            CHECK(id[round][1] == 16u + other_cluster);
            par = by_path(&w.r, path[1]) != NULL ? by_path(&w.r, path[1])->par_id : 0u;
            CHECK(par == 16u + (pass ? l.extent[sub] : l.first_cluster[sub]));
            for (i = 0; i < 5u; i++) /* a catalog ID is a signed long to the File Manager and the Finder */
                CHECK(id[round][i] < 0x7FFFFFFFu);
            for (i = 2; i < 5u; i++) {
                CHECK(id[round][i] >= 0x40000000u);
                for (j = 2; j < i; j++)
                    CHECK(id[round][i] != id[round][j]);
            }
            vol_close(&w);
        }
        if (!pass) { /* FAT: data that did not move keeps its ID (an ISO disc is written as a whole) */
            CHECK(id[0][0] != 0u);
        }
    }

    /* two entries that start at the same cluster: the second one gets an ID of the other kind */
    gWhere = "ids-crosslink";
    t.n = 0;
    pfs_add(&t, -1, "a.bin", 100, 0);
    pfs_add(&t, -1, "b.bin", 100, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    pfs_le16(img + l.entry_offset[1] + 26, l.first_cluster[0]);
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(id_of(&w, "a.bin") == 16u + l.first_cluster[0]);
        CHECK(id_of(&w, "b.bin") >= 0x40000000u && id_of(&w, "b.bin") < 0x7FFFFFFFu);
        vol_close(&w);
    }
}

/* ---- hostile chains (the review's slow20.img and big.img) ------------------------------------------------ */

/* The most device reads a mount makes (512-byte blocks, default options): see pc_volume.h. */
static uint32_t mount_read_limit(uint32_t fat_units)
{
    return 40000u + (131072u + 4u * fat_units) + 4u * 20000u + 64u + 4u;
}

/* The most device reads one pcv_read of `count` sectors makes on a volume of up to 2^20 clusters. */
static uint32_t read_limit(uint32_t count)
{
    return 32u + 3u * count + 64u;
}

static void set_entry(uint8_t *img, const pfs_layout *l, int item, uint32_t first, uint32_t size)
{
    uint8_t *e = img + l->entry_offset[item];

    pfs_le16(e + 20, first >> 16);
    pfs_le16(e + 26, first & 0xFFFFu);
    pfs_le32(e + 28, size);
}

/*
 * A volume of which nearly all clusters form one chain that goes back and forth between two FAT sectors that
 * share a place in any small cache. `order` receives the chain.
 */
static uint32_t scatter(uint8_t *img, uint32_t type, const pfs_layout *l, uint32_t *order)
{
    pfs_fat f;
    uint32_t per = type == 32 ? 128u : 256u, step = type == 32 ? 256u : 16u, u, i, n = 0;
    uint32_t units = (l->clusters + 2u + per - 1u) / per;

    memset(&f, 0, sizeof f);
    f.img = img;
    f.l = (pfs_layout *)l;
    f.type = type;
    for (u = 0; u + step < units; u++) {
        if ((u / step) % 2u != 0u)
            continue;
        for (i = 0; i < per; i++) {
            uint32_t a = u * per + i, b = (u + step) * per + i;
            if (a >= 2u && b < l->clusters + 2u && pfs_fat_get(&f, a) == 0u && pfs_fat_get(&f, b) == 0u) {
                order[n++] = a;
                order[n++] = b;
            }
        }
    }
    for (i = 0; i < n; i++)
        pfs_fat_set(&f, order[i], i + 1u < n ? order[i + 1u] : 0x0FFFFFFFu);
    return n;
}

static void test_review_hostile(void)
{
    enum { SIDECARS = 20 };
    static pfs_tree t;
    static pfs_layout l;
    static char name[2 * SIDECARS][16];
    uint8_t *img = (uint8_t *)ch_xmalloc(70000u * 512u);
    uint32_t *order = (uint32_t *)ch_xmalloc(70000u * sizeof *order);
    uint32_t type, i, k, chain, bytes, mode;
    char where[64];

    for (type = 16; type <= 32; type += 16) {
        pfs_fat_opt f = { 16, 1, 65500, 1, NULL, 0 };
        if (type == 32) {
            f.type = 32;
            f.sectors = 68000;
        }
        /* 20 "._" files of 30 MB, each starting at another cluster of the chain; with mode 0 their headers
         * point far into the file, with mode 1 they look right */
        for (mode = 0; mode < 2u; mode++) {
            test_dev d;
            test_mem m = { 0, 0, 0 };
            pcv_volume *v = NULL;
            uint8_t h[512];
            pcv_info in;

            snprintf(where, sizeof where, "slow-sidecars fat%lu mode %lu", (unsigned long)type, (unsigned long)mode);
            gWhere = where;
            t.n = 0;
            for (i = 0; i < SIDECARS; i++) {
                snprintf(name[2 * i], 16, "F%05lu.TXT", (unsigned long)i);
                snprintf(name[2 * i + 1], 16, "._F%05lu.TXT", (unsigned long)i);
                pfs_add(&t, -1, name[2 * i], 0, 0);
                pfs_add(&t, -1, name[2 * i + 1], 0, 0);
            }
            bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
            CHECK(bytes != 0u);
            chain = scatter(img, type, &l, order);
            memset(h, 0, sizeof h);
            pfs_be32(h, 0x00051607u);
            pfs_be32(h + 4, 0x00020000u);
            pfs_be16(h + 24, 8);
            for (k = 0; k < 8u; k++) {
                pfs_be32(h + 26 + 12u * k, 9);
                pfs_be32(h + 30 + 12u * k, mode ? 200u : 28900000u - 512000u * k);
                pfs_be32(h + 34 + 12u * k, 32);
            }
            for (i = 0; i < chain; i++)
                memcpy(img + l.data_offset + (size_t)(order[i] - 2u) * 512u, h, 512);
            for (i = 0; i < SIDECARS; i++)
                set_entry(img, &l, (int)(2u * i + 1u), order[i], 29000000u);
            test_dev_init(&d, img, bytes, 512);
            CHECK(mount(&d, &m, NULL, &v) == PCV_OK);
            printf("hostile: %s: %lu reads at mount\n", where, (unsigned long)d.reads);
            CHECK(d.reads <= mount_read_limit(l.fat_bytes / 512u));
            if (type == 16)
                CHECK(d.reads < 2000u);
            if (v != NULL) {
                pcv_get_info(v, &in);
                if (mode == 0u)
                    CHECK(in.files == 2u * SIDECARS); /* shown as plain files */
                CHECK(check_mounted(v));
                pcv_unmount(v);
            }
            CHECK(m.live == 0u && d.out_of_range == 0u);
        }

        /* one 30 MB file on the same chain: reads from the end backwards */
        snprintf(where, sizeof where, "scattered fat%lu", (unsigned long)type);
        gWhere = where;
        t.n = 0;
        pfs_add(&t, -1, "BIG.DAT", 0, 0);
        bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
        chain = scatter(img, type, &l, order);
        CHECK(chain > 56000u);
        chain = 56000u;
        for (i = 0; i < chain; i++)
            pfs_le32(img + l.data_offset + (size_t)(order[i] - 2u) * 512u, i);
        set_entry(img, &l, 0, order[0], chain * 512u);
        {
            static vol w;

            memset(&w, 0, sizeof w);
            test_dev_init(&w.d, img, bytes, 512);
            CHECK(mount(&w.d, &w.m, NULL, &w.v) == PCV_OK);
            printf("hostile: %s: %lu reads at mount\n", where, (unsigned long)w.d.reads);
            CHECK(w.d.reads <= mount_read_limit(l.fat_bytes / 512u));
            if (w.v != NULL) {
                uint8_t s[64 * 512];
                uint32_t start = 0, most = 0, at, before;
                pcv_info in;

                pcv_get_info(w.v, &in);
                CHECK(in.damaged == 0u);
                /* the file's first sector, from the volume */
                CHECK(pcv_read(w.v, 2, 1, s) == PCV_OK);
                {
                    uint32_t al_start = ch_rd16(s + 28), spab = ch_rd32(s + 20) / 512u, ct = ch_rd16(s + 150);
                    uint32_t ct_len = ch_rd16(s + 152) * spab;
                    for (at = 0; at < ct_len && start == 0u; at++) {
                        uint32_t n, j;
                        CHECK(pcv_read(w.v, al_start + ct * spab + at, 1, s) == PCV_OK);
                        if (s[8] != 0xFF)
                            continue;
                        n = ch_rd16(s + 10);
                        for (j = 0; j < n; j++) {
                            const uint8_t *key = s + ch_rd16(s + 510 - 2 * j);
                            const uint8_t *rec = key + ((key[0] + 2u) & ~1u);
                            if (rec[0] == 2 && ch_rd32(rec + 26) != 0u) /* not the empty "Icon\r" */
                                start = al_start + ch_rd16(rec + 74) * spab;
                        }
                    }
                }
                CHECK(start != 0u);
                for (i = 0; i < 300u; i++) {
                    at = i < 150u ? chain - 1u - i * 7u : rnd(chain);
                    before = w.d.reads;
                    CHECK(pcv_read(w.v, start + at, 1, s) == PCV_OK && pfs_le_get32(s) == at);
                    if (w.d.reads - before > most)
                        most = w.d.reads - before;
                }
                CHECK(most <= read_limit(1));
                printf("hostile: %s: at most %lu reads for one sector\n", where, (unsigned long)most);
                before = w.d.reads;
                CHECK(pcv_read(w.v, start + chain / 2u, 64, s) == PCV_OK && pfs_le_get32(s + 63 * 512) == chain / 2u + 63u);
                CHECK(w.d.reads - before <= read_limit(64));
                pcv_unmount(w.v);
            }
            CHECK(w.m.live == 0u && w.d.out_of_range == 0u);
        }
    }
    free(order);
    free(img);
}

/* Loops in chains: a file gives an error and counts as damaged; a folder lists nothing twice. */
static void test_review_loops(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    static char name[60][16];
    pfs_fat_opt f = { 16, 1, 8000, 1, NULL, 0 };
    pfs_fat fat;
    uint32_t bytes, i, c, loop_at;
    int dir;

    gWhere = "file-loop";
    t.n = 0;
    pfs_add(&t, -1, "LF.DAT", 5u * 512u, 0);
    pfs_add(&t, -1, "ok.dat", 3u * 512u, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    memset(&fat, 0, sizeof fat);
    fat.img = img;
    fat.l = &l;
    fat.type = 16;
    c = l.first_cluster[0];
    pfs_fat_set(&fat, pfs_fat_get(&fat, c), c);
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(w.in.damaged == 1u && w.errors == 5u); /* all its sectors: never repeated data */
        vol_close(&w);
    }

    gWhere = "dir-loop";
    t.n = 0;
    dir = pfs_add(&t, -1, "LOOP", 0, PFS_F_DIR);
    for (i = 0; i < 46u; i++) {
        snprintf(name[i], 16, "X%02lu", (unsigned long)i);
        pfs_add(&t, dir, name[i], 0, 0);
    }
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    c = l.first_cluster[dir];
    loop_at = pfs_fat_get(&fat, c);
    pfs_fat_set(&fat, loop_at, c); /* two clusters, round and round */
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(w.in.damaged == 1u && w.in.files == 30u); /* 32 entries less "." and ".." */
        for (i = 0; i < w.r.n; i++)
            CHECK(strchr(w.r.file[i].name, '#') == NULL);
        vol_close(&w);
    }
}

static void test_review_iso(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    pfs_iso_opt o = { 1, 0, "A VOLUME LABEL WITH 31 CHARS" };
    uint32_t bytes;
    const ch_hfs_file *h;

    gWhere = "iso-semicolon";
    t.n = 0;
    pfs_add(&t, -1, "x;y.txt", 10, 0);
    pfs_add(&t, -1, "v1;2.txt", 10, 0);
    pfs_add(&t, -1, "a;1", 10, 0); /* a name, then the writer's version ";1" */
    bytes = pfs_build_iso(img, PFS_IMAGE_MAX, &o, t.item, t.n, &l);
    CHECK(vol_open(&w, img, bytes, 2048));
    if (w.v != NULL) {
        CHECK(by_path(&w.r, "x;y.txt") != NULL && by_path(&w.r, "v1;2.txt") != NULL && by_path(&w.r, "a;1") != NULL);
        /* the label: the longer one of the primary descriptor, when the Joliet one is its start */
        CHECK(w.in.name_len > 16u && memcmp(w.in.name, "A VOLUME LABEL WITH", 19) == 0);
        vol_close(&w);
    }

    /* an all-zero date: the date of the volume */
    gWhere = "iso-zero-date";
    t.n = 0;
    pfs_add(&t, -1, "HELLO.TXT", 10, 0);
    bytes = pfs_build_iso(img, PFS_IMAGE_MAX, &o, t.item, t.n, &l);
    memset(img + l.entry_offset[0] + 18, 0, 6);
    memcpy(img + 16 * 2048 + 813, "2001020304050600", 16);
    CHECK(vol_open(&w, img, bytes, 2048));
    if (w.v != NULL) {
        h = by_path(&w.r, "HELLO.TXT");
        CHECK(h != NULL && ch_rd32(record_of(&w.r, h) + 48) == ch_rd32(w.o + 1024 + 2) &&
              ch_rd32(w.o + 1024 + 2) != 0u);
        vol_close(&w);
    }
}

/* Whether the folder called name (ASCII) in the folder whose catalog ID is parent has the invisible flag;
 * the ID of the folder found goes to *id. */
static int folder_flag(vol *w, uint32_t parent, const char *name, uint32_t *id)
{
    const uint8_t *ct = w->r.ct.p;
    uint32_t node = ch_rd32(ct + 24);

    while (node != 0u) {
        const uint8_t *n = ct + (size_t)node * 512u;
        uint32_t i, num = ch_rd16(n + 10);
        for (i = 0; i < num; i++) {
            const uint8_t *k = n + ch_rd16(n + 510 - 2 * i), *d = k + ((k[0] + 2u) & ~1u);
            if (d[0] == 1u && ch_rd32(k + 2) == parent && k[6] == strlen(name) && memcmp(k + 7, name, k[6]) == 0) {
                if (id != NULL)
                    *id = ch_rd32(d + 6);
                return (ch_rd16(d + 30) & 0x4000u) != 0u;
            }
        }
        node = ch_rd32(n);
    }
    CHECK(!"folder not found");
    return 0;
}

static int folder_invisible(vol *w, const char *name)
{
    return folder_flag(w, 2, name, NULL);
}

static int folder_invisible_under(vol *w, const char *outer, const char *name)
{
    uint32_t id = 0;

    folder_flag(w, 2, outer, &id);
    return folder_flag(w, id, name, NULL);
}

/* What the owner approved (2026-12-25): the disk's own label, else "PC Disk" / "PC CD"; what Windows leaves
 * behind and "._" files are invisible; which program opens what. */
static int name_is(const vol *w, const char *s)
{
    return w->in.name_len == strlen(s) && memcmp(w->in.name, s, w->in.name_len) == 0;
}

static int invisible(vol *w, const char *path)
{
    const ch_hfs_file *f = by_path(&w->r, path);

    CHECK(f != NULL);
    return f != NULL && (ch_rd16(record_of(&w->r, f) + 12) & 0x4000u) != 0u;
}

static void test_approved(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    static const struct { const char *label, *want; } fat[] = {
        { NULL, "PC Disk" }, { "NO NAME", "PC Disk" }, { "No Name", "PC Disk" }, { "HOLIDAY", "HOLIDAY" },
        { "NO NAMES", "NO NAMES" },
    };
    static const struct { uint32_t joliet; const char *label, *want; } iso[] = {
        { 0, NULL, "PC CD" }, { 1, NULL, "PC CD" }, { 0, "NO NAME", "PC CD" }, { 1, "NO NAME", "PC CD" },
        { 1, "BACKUP", "BACKUP" },
    };
    static const struct { const char *name, *type; } kind[] = {
        { "a.txt", "TEXTCpVw" }, { "a.htm", "TEXTCpVw" }, { "a.html", "TEXTCpVw" }, { "a.jpeg", "JPEGCpVw" },
        { "a.pict", "PICTCpVw" }, { "a.pct", "PICTCpVw" }, { "a.aiff", "AIFFCpVw" }, { "a.jpg", "JPEGCpVw" }, { "a.gif", "GIFfCpVw" },
        { "a.wav", "WAVECpVw" }, { "a.aif", "AIFFCpVw" }, { "a.mov", "MooVCpVw" }, { "a.avi", "VfW CpVw" },
        { "a.png", "????????" }, { "a.bmp", "????????" }, { "a.pdf", "????????" }, { "a.sit", "????????" }, { "a.xyz", "????????" },
    };
    pfs_fat_opt f = { 16, 1, 8000, 1, NULL, 0 };
    uint32_t bytes, i, j;
    int dir;

    t.n = 0;
    pfs_add(&t, -1, "one.txt", 10, 0);
    for (i = 0; i < sizeof fat / sizeof fat[0]; i++) {
        gWhere = fat[i].want;
        f.label = fat[i].label;
        bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
        CHECK(vol_open(&w, img, bytes, 512));
        if (w.v != NULL) {
            CHECK(name_is(&w, fat[i].want));
            vol_close(&w);
        }
    }
    /* "NO NAME" in the root folder's label entry does not replace the boot sector's own label */
    gWhere = "root NO NAME";
    f.label = "HOLIDAY";
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    for (j = 0; j + 32u <= bytes; j += 32u)
        if (memcmp(img + j, "HOLIDAY    ", 11) == 0 && img[j + 11] == 0x08u) {
            memcpy(img + j, "NO NAME    ", 11);
            break;
        }
    CHECK(j + 32u <= bytes && vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        CHECK(name_is(&w, "HOLIDAY"));
        vol_close(&w);
    }
    /* a root folder label padded with NULs, not spaces */
    {
        static const struct { const char *nul, *want; } pad[] = { { "DATA", "DATA" }, { "NO NAME", "PC Disk" } };
        for (i = 0; i < 2u; i++) {
            gWhere = pad[i].want;
            f.label = "QQQQQQQ";
            bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
            memcpy(img + 43, "NO NAME    ", 11); /* nothing from the boot sector */
            for (j = 0; j + 32u <= bytes; j += 32u)
                if (memcmp(img + j, "QQQQQQQ    ", 11) == 0 && img[j + 11] == 0x08u) {
                    memset(img + j, 0, 11);
                    memcpy(img + j, pad[i].nul, strlen(pad[i].nul));
                    break;
                }
            CHECK(j + 32u <= bytes && vol_open(&w, img, bytes, 512));
            if (w.v != NULL) {
                CHECK(name_is(&w, pad[i].want));
                vol_close(&w);
            }
        }
        f.label = "HIDE";
    }
    /* the same behind the labels of a CD, primary and Joliet */
    for (j = 0; j < 2u; j++) {
        pfs_iso_opt o = { 0, 0, "DATA" };
        uint8_t *d;
        gWhere = "CD label with NULs";
        o.joliet = (int)j;
        bytes = pfs_build_iso(img, PFS_IMAGE_MAX, &o, t.item, t.n, &l);
        d = img + 16u * 2048u + 40u;
        memset(d + 4, 0, 28);
        if (j != 0u)
            memset(d + 2048u + 8u, 0, 24);
        CHECK(vol_open(&w, img, bytes, 2048));
        if (w.v != NULL) {
            CHECK(name_is(&w, "DATA"));
            vol_close(&w);
        }
    }
    for (i = 0; i < sizeof iso / sizeof iso[0]; i++) {
        pfs_iso_opt o = { 0, 0, NULL };
        gWhere = iso[i].want;
        o.joliet = (int)iso[i].joliet;
        o.label = iso[i].label;
        bytes = pfs_build_iso(img, PFS_IMAGE_MAX, &o, t.item, t.n, &l);
        CHECK(vol_open(&w, img, bytes, 2048));
        if (w.v != NULL) {
            CHECK(name_is(&w, iso[i].want));
            vol_close(&w);
        }
    }

    /* none of these has the DOS hidden attribute */
    gWhere = "left behind";
    f.label = "HIDE";
    t.n = 0;
    dir = pfs_add(&t, -1, "System Volume Information", 0, PFS_F_DIR);
    pfs_add(&t, dir, "IndexerVolumeGuid", 10, 0);
    dir = pfs_add(&t, -1, "$RECYCLE.BIN", 0, PFS_F_DIR);
    pfs_add(&t, dir, "old.txt", 10, 0);
    dir = pfs_add(&t, -1, "Photos", 0, PFS_F_DIR);
    pfs_add(&t, dir, "Thumbs.db", 10, 0);
    pfs_add(&t, dir, "THUMBS.DB.txt", 10, 0);
    pfs_add(&t, -1, "._orphan", 10, 0);
    pfs_add(&t, -1, "thumbs.DB", 10, 0);
    pfs_add(&t, -1, "seen.txt", 10, 0);
    dir = pfs_add(&t, -1, "RECYCLER", 0, PFS_F_DIR);
    pfs_add(&t, dir, "desktop.ini", 10, 0);
    pfs_add(&t, -1, "Desktop.INI", 10, 0);
    pfs_add(&t, -1, "RECYCLER.txt", 10, 0);
    /* a user's own folders of those names further down stay; the files are Windows' wherever they are */
    dir = pfs_add(&t, -1, "Mine", 0, PFS_F_DIR);
    pfs_add(&t, dir, "System Volume Information", 0, PFS_F_DIR);
    pfs_add(&t, dir, "$RECYCLE.BIN", 0, PFS_F_DIR);
    j = (uint32_t)pfs_add(&t, dir, "Recycler", 0, PFS_F_DIR);
    pfs_add(&t, (int)j, "Thumbs.db", 10, 0);
    pfs_add(&t, (int)j, "desktop.ini", 10, 0);
    pfs_add(&t, (int)j, "._x", 10, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        /* a folder has no file record; its flags are read from the catalog: see folder_invisible */
        CHECK(folder_invisible(&w, "System Volume Information"));
        CHECK(folder_invisible(&w, "$RECYCLE.BIN"));
        CHECK(!folder_invisible(&w, "Photos"));
        CHECK(invisible(&w, "Photos:Thumbs.db"));
        CHECK(invisible(&w, "thumbs.DB"));
        CHECK(invisible(&w, "._orphan"));
        CHECK(!invisible(&w, "Photos:THUMBS.DB.txt"));
        CHECK(!invisible(&w, "seen.txt"));
        CHECK(folder_invisible(&w, "RECYCLER"));
        CHECK(invisible(&w, "RECYCLER:desktop.ini"));
        CHECK(invisible(&w, "Desktop.INI"));
        CHECK(!invisible(&w, "RECYCLER.txt"));
        CHECK(!folder_invisible_under(&w, "Mine", "System Volume Information"));
        CHECK(!folder_invisible_under(&w, "Mine", "$RECYCLE.BIN"));
        CHECK(!folder_invisible_under(&w, "Mine", "Recycler"));
        CHECK(invisible(&w, "Mine:Recycler:Thumbs.db"));
        CHECK(invisible(&w, "Mine:Recycler:desktop.ini"));
        CHECK(invisible(&w, "Mine:Recycler:._x"));
        vol_close(&w);
    }

    gWhere = "kinds";
    t.n = 0;
    for (i = 0; i < sizeof kind / sizeof kind[0]; i++)
        pfs_add(&t, -1, kind[i].name, 10, 0);
    bytes = pfs_build_fat(img, &f, t.item, t.n, &l);
    CHECK(vol_open(&w, img, bytes, 512));
    if (w.v != NULL) {
        for (i = 0; i < sizeof kind / sizeof kind[0]; i++) {
            const ch_hfs_file *h = by_path(&w.r, kind[i].name);
            gWhere = kind[i].name;
            CHECK(h != NULL && memcmp(record_of(&w.r, h) + 4, kind[i].type, 8) == 0);
        }
        vol_close(&w);
    }
}

/* The volume's own icon: the root folder's custom icon flag and an invisible "Icon\r" file whose resource fork
 * holds the six pictures. Returns the fork (in the dumped image) or NULL. */
static const uint8_t *icon_fork(vol *w, uint32_t *len)
{
    const ch_hfs_file *f = by_path(&w->r, "Icon\r");
    const uint8_t *r, *m;

    CHECK(f != NULL);
    if (f == NULL)
        return NULL;
    r = record_of(&w->r, f);
    CHECK(memcmp(r + 4, "iconMACS", 8) == 0 && (ch_rd16(r + 12) & 0x4000u) != 0u && ch_rd32(r + 26) == 0u);
    m = w->o + 1024;
    *len = ch_rd32(r + 36);
    return w->o + (size_t)ch_rd16(m + 28) * 512u + (size_t)ch_rd16(r + 86) * ch_rd32(m + 20);
}

static void test_icons(uint8_t *img)
{
    static pfs_tree t;
    static pfs_layout l;
    static vol w;
    static const struct { const char *type; uint32_t len; } want[6] = {
        { "ICN#", 256 }, { "icl4", 512 }, { "icl8", 1024 }, { "ics#", 64 }, { "ics4", 128 }, { "ics8", 256 },
    };
    static uint8_t first[1024];
    pfs_fat_opt f = { 16, 1, 8000, 1, NULL, 0 };
    pfs_iso_opt o = { 1, 0, NULL };
    uint32_t cd, i, bytes, len, root;

    t.n = 0;
    pfs_add(&t, -1, "one.txt", 10, 0);
    pfs_add(&t, -1, "Icon_", 10, 0);
    for (cd = 0; cd < 2u; cd++) {
        const uint8_t *fork, *map;

        gWhere = cd ? "icon of a CD" : "icon of a disk";
        bytes = cd ? pfs_build_iso(img, PFS_IMAGE_MAX, &o, t.item, t.n, &l) : pfs_build_fat(img, &f, t.item, t.n, &l);
        CHECK(vol_open(&w, img, bytes, cd ? 2048 : 512));
        if (w.v == NULL)
            continue;
        CHECK(w.in.files == 2u && w.errors == 0u);
        /* the root folder's record: the first record of the first leaf; frFlags of its Finder information */
        root = ch_rd32(w.r.ct.p + 24) * 512u + 14u;
        root += (w.r.ct.p[root] + 2u) & ~1u;
        CHECK(w.r.ct.p[root] == 1u && ch_rd16(w.r.ct.p + root + 30) == 0x0400u);
        fork = icon_fork(&w, &len);
        CHECK(fork != NULL && len >= 256u && ch_rd32(fork) == 256u && ch_rd32(fork + 4) + ch_rd32(fork + 12) == len);
        if (fork != NULL && len >= 256u) {
            map = fork + ch_rd32(fork + 4);
            CHECK(ch_rd16(map + 24) == 28u && ch_rd16(map + 28) == 5u);
            for (i = 0; i < 6u; i++) {
                const uint8_t *e = map + 30 + 8 * i, *ref = map + 28 + ch_rd16(e + 6);
                const uint8_t *d = fork + 256 + (ch_rd32(ref + 4) & 0xFFFFFFu);

                gWhere = want[i].type;
                CHECK(memcmp(e, want[i].type, 4) == 0 && ch_rd16(e + 4) == 0u);
                CHECK(ch_rd16(ref) == 0xBFB9u && ch_rd32(d) == want[i].len);
                if (i == 0u) { /* the picture lies inside its mask, and there is one */
                    uint32_t k, any = 0, out = 0;
                    for (k = 0; k < 128u; k++) {
                        any |= d[4 + 128 + k];
                        out |= (uint32_t)(d[4 + k] & ~d[4 + 128 + k]);
                    }
                    CHECK(any != 0u && out == 0u);
                }
                if (i == 2u) {
                    /* the drawings the owner chose (2026-12-25): both have a blue plate, the disk's at
                     * row 16, the CD's (the upright disc) at row 28 */
                    CHECK(d[4 + (cd ? 28 * 32 + 10 : 16 * 32 + 9)] == 211u);
                    if (cd == 0u)
                        memcpy(first, d + 4, 1024);
                    else
                        CHECK(memcmp(first, d + 4, 1024) != 0);
                }
            }
        }
        vol_close(&w);
    }
}

int main(int argc, char **argv)
{
    uint8_t *img = (uint8_t *)ch_xmalloc(PFS_IMAGE_MAX * 4u);
    const char *out_dir = argc > 1 ? argv[1] : NULL;

    test_sample(img, out_dir);
    test_probe(img);
    test_options(img);
    test_large_files(img);
    test_size_for_icon(img);
    test_block_count_limit(img);
    test_damaged(img);
    test_failures(img);
    test_review_fat(img);
    test_review_iso(img);
    test_review_hfs(img);
    test_review_ids(img);
    test_approved(img);
    test_icons(img);
    test_review_loops(img);
    test_review_hostile();
    test_fuzz(img);
    test_memory(0);
    test_memory(1);
    free(img);
    printf("test_pc_volume_host: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
