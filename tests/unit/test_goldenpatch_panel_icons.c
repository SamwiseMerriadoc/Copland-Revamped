/*
 * test_goldenpatch_panel_icons.c — goldenpatch panel_icons_install (B4 batch 21): the Finder icons that a contributor
 * redrew for control panels (tools/host/goldenpatch/panel_icons_data.h) are appended to the resource forks of
 * those panels, as the custom icon (resource ID -16455, Finder flag 0x0400). Asset-free (Rule 17): a small synthetic HFS volume is made here, with a Control Panels folder, the
 * thirteen panels (each an 'APPL' of its creator with a resource fork of 'cfrg' and 'SIZE', three also 'CpPD')
 * and a ninth file that must stay as it is. The operation runs on it through the same hook as the other guards.
 *
 * usage: test_goldenpatch_panel_icons <scratch dir>               (runs every case, each in a child process)
 *        test_goldenpatch_panel_icons <scratch dir> --child CASE  (one case; the refusals end through ch_die)
 *
 * The cases: the happy path (the new fork parses with the real parser and with ch_rsrc_get, every old resource
 * keeps its bytes and its place, the new resources are exactly what panel_icons_data.h holds, 0x0400 is set and
 * the other flags stay, the logical length is the new fork's, the physical length and every other byte are as
 * before); a second run; the refusals (missing panel, wrong creator, wrong type, a fork that has an icon of ID
 * 128 or -16455, a fork that is damaged or missing, a fork that does not fit its allocation,
 * a row at the end of the list that is refused); and that a refusal leaves the disk as it was (all panels are
 * checked before the first is written).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/rsrc.h"
#include "stage4b.h"
#include "stage4b_test.h"
#include "panel_icons_data.h"

enum { AL_BLK = 2048, HFS_LBA = 4, AL_BL_ST = 4, IMG = 131072, NBLK = 56, CAT_NODES = 8 }; /* catalog: nodes 0 to 7 */

typedef struct {
    const char *name;
    uint32_t parent;
    const char *type, *creator;
    uint16_t flags;
    int blocks;     /* allocation blocks of the resource fork */
    ch_buf rsrc;    /* its content */
    uint32_t cnid;
} spec;

static spec g_files[16];
static size_t g_nfiles;
static uint8_t g_img[IMG];
static ch_buf g_work;
static ch_hfs g_v;
static const char *g_dir;
static char g_path[1200];
static uint8_t g_before[IMG]; /* the image as the operation got it */

static size_t put_key(uint8_t *node, size_t rec, uint32_t par, const char *name)
{
    size_t nlen = strlen(name), klen = 6 + nlen;
    node[rec] = (uint8_t)klen;
    ch_wr32(node + rec + 2, par);
    node[rec + 6] = (uint8_t)nlen;
    memcpy(node + rec + 7, name, nlen);
    return rec + 1 + klen + ((1 + klen) % 2);
}

/* a resource fork of 'cfrg' 0 and 'SIZE' -1 (and the extras), as the project's programs have */
static void fork_of(ch_buf *out, int extra_type)
{
    static const uint8_t cfrg[] = "cfrg-0-data-of-this-test";
    static const uint8_t size[] = "\x58\xE0\x00\x40\x00\x00\x00\x40\x00\x00";
    static const uint8_t cppd[] = "CpPD-128: the window of a placeholder";
    ch_resource res[4];
    size_t n = 0;
    memcpy(res[n].type, "cfrg", 4), res[n].id = 0, res[n].data = cfrg, res[n].len = sizeof cfrg - 1, n++;
    memcpy(res[n].type, "SIZE", 4), res[n].id = -1, res[n].data = size, res[n].len = 10, n++;
    if (extra_type == 1)
        memcpy(res[n].type, "CpPD", 4), res[n].id = 128, res[n].data = cppd, res[n].len = sizeof cppd - 1, n++;
    ch_rsrc_build(res, n, out);
}

static void add(const char *name, uint32_t parent, const char *type, const char *creator, uint16_t flags, int blocks,
                int extra)
{
    spec *s = &g_files[g_nfiles++];
    s->name = name;
    s->parent = parent;
    s->type = type;
    s->creator = creator;
    s->flags = flags;
    s->blocks = blocks;
    s->cnid = (uint32_t)(100 + g_nfiles);
    ch_buf_init(&s->rsrc);
    fork_of(&s->rsrc, extra);
}

/* The volume: folders Vol (2), "Mac OS Folder" (16), "Control Panels" (17); the files in g_files, each with its
 * resource fork after the catalog, `blocks` blocks long. */
static void build_volume(void)
{
    size_t hfs_base = (size_t)HFS_LBA * 512, mdb = hfs_base + 1024, ab = hfs_base + (size_t)AL_BL_ST * 512;
    uint8_t *n0, *n[7];
    size_t rec, d, i, block = CAT_NODES * 512 / AL_BLK, next_block, count[7] = {0, 0, 0, 0, 0, 0, 0};
    unsigned slot;

    memset(g_img, 0, sizeof g_img);
    ch_wr16(g_img, 0x4552);
    ch_wr16(g_img + 2, 512);
    ch_wr32(g_img + 4, IMG / 512);
    ch_wr16(g_img + 512, 0x504D);
    ch_wr32(g_img + 512 + 4, 1);
    ch_wr32(g_img + 512 + 8, HFS_LBA);
    ch_wr32(g_img + 512 + 12, IMG / 512 - HFS_LBA);
    memcpy(g_img + 512 + 48, "Apple_HFS", 9);
    g_img[mdb] = 'B';
    g_img[mdb + 1] = 'D';
    ch_wr32(g_img + mdb + 20, AL_BLK);
    ch_wr16(g_img + mdb + 18, NBLK);       /* drNmAlBlks */
    ch_wr16(g_img + mdb + 14, 3);          /* drVBMSt */
    ch_wr16(g_img + mdb + 28, AL_BL_ST);
    ch_wr32(g_img + mdb + 146, CAT_NODES * 512);
    ch_wr16(g_img + mdb + 150, 0);
    ch_wr16(g_img + mdb + 152, (uint16_t)block);
    ch_wr16(g_img + mdb + 34, (uint16_t)(NBLK - 40)); /* drFreeBks */
    n0 = g_img + ab;
    n0[8] = 0x01;
    ch_wr16(n0 + 10, 3);
    n[0] = g_img + ab + 512;
    n[1] = g_img + ab + 1024;
    n[2] = g_img + ab + 1536;
    n[3] = g_img + ab + 2048;
    n[4] = g_img + ab + 2560;
    n[5] = g_img + ab + 3072;
    n[6] = g_img + ab + 3584;
    for (slot = 0; slot < 7; slot++) {
        n[slot][8] = 0xFF;
        ch_wr16(n[slot] + 10, 0);
    }
    /* node 1: the folders */
    {
        static const struct {
            uint32_t par, id;
            const char *name;
        } folders[3] = {{1, 2, "Vol"}, {2, 16, "Mac OS Folder"}, {16, 17, "Control Panels"}};
        rec = 14;
        for (i = 0; i < 3; i++) {
            d = put_key(n[0], rec, folders[i].par, folders[i].name);
            ch_wr16(n[0] + 512 - 2 * (count[0] + 1), (uint16_t)rec);
            count[0]++;
            n[0][d] = 1;
            ch_wr32(n[0] + d + 6, folders[i].id);
            rec = d + 70;
        }
        ch_wr16(n[0] + 10, (uint16_t)count[0]);
    }
    /* the files, spread over nodes 2 to 7, three in each */
    next_block = block; /* the first block after the catalog */
    {
        size_t at[7] = {0, 14, 14, 14, 14, 14, 14};
        for (i = 0; i < g_nfiles; i++) {
            spec *s = &g_files[i];
            unsigned nd = 1 + (unsigned)(i / 3);
            size_t k;
            rec = at[nd];
            d = put_key(n[nd], rec, s->parent, s->name);
            ch_wr16(n[nd] + 512 - 2 * (count[nd] + 1), (uint16_t)rec);
            count[nd]++;
            n[nd][d] = 2;
            memcpy(n[nd] + d + 4, s->type, 4);
            memcpy(n[nd] + d + 8, s->creator, 4);
            ch_wr16(n[nd] + d + 12, s->flags);
            ch_wr32(n[nd] + d + 20, s->cnid);
            ch_wr32(n[nd] + d + 36, (uint32_t)s->rsrc.len);
            ch_wr32(n[nd] + d + 40, (uint32_t)(s->blocks * AL_BLK));
            ch_wr16(n[nd] + d + 86, (uint16_t)next_block);
            ch_wr16(n[nd] + d + 88, (uint16_t)s->blocks);
            memcpy(g_img + ab + next_block * AL_BLK, s->rsrc.p, s->rsrc.len);
            for (k = 0; k < (size_t)s->blocks; k++)
                g_img[hfs_base + 3 * 512 + (next_block + k) / 8] |= (uint8_t)(0x80 >> ((next_block + k) % 8));
            next_block += (size_t)s->blocks;
            at[nd] = d + 102;
        }
        for (slot = 1; slot < 7; slot++)
            ch_wr16(n[slot] + 10, (uint16_t)count[slot]);
    }
    for (i = 0; i < block; i++) /* the catalog's own block */
        g_img[hfs_base + 3 * 512 + i / 8] |= (uint8_t)(0x80 >> (i % 8));
}

/* opens the volume from a file in the scratch folder (ch_hfs_open takes a path) and loads it into g_work */
static void open_volume(void)
{
    snprintf(g_path, sizeof g_path, "%s/panel_icons_synthetic.img", g_dir);
    if (ch_write_file(g_path, g_img, sizeof g_img) != 0)
        ch_die("cannot write %s", g_path);
    ch_hfs_open(g_path, &g_v);
    if (ch_read_file(g_path, &g_work) != 0)
        ch_die("cannot read %s", g_path);
}

static void default_files(void)
{
    g_nfiles = 0;
    add("Appearance", 17, "APPL", "CpAp", 0x0100, 2, 0);
    add("Control Strip", 17, "APPL", "CpCS", 0, 2, 0);
    add("Extensions Manager", 17, "APPL", "CpXM", 0x4000, 2, 0);
    add("File Exchange", 17, "APPL", "CpFX", 0, 2, 1);
    add("Keyboard", 17, "APPL", "CpKb", 0x0100, 2, 0);
    add("Keychain Access", 17, "APPL", "CpKC", 0, 2, 1);
    add("Apple Menu Options", 17, "APPL", "CpAM", 0x0100, 2, 0);
    add("TCP/IP", 17, "APPL", "CpTC", 0, 2, 1);
    add("Date & Time", 17, "APPL", "CpDT", 0x0100, 2, 0);
    add("DialAssist", 17, "APPL", "CpDA", 0, 2, 1);
    add("File Sharing", 17, "APPL", "CpFS", 0, 2, 1);
    add("File Synchronization", 17, "APPL", "CpSy", 0x0100, 2, 0);
    add("Speech", 17, "APPL", "CpSp", 0, 2, 1);
    add("Mouse", 17, "APPL", "CpMo", 0x0100, 2, 0);
}

/* ---- looking at the result */

/* fail exits, so it never returns (same declspec pattern as ch_die in buf.h); with the attribute
 * MSVC and GCC both see through callers that end with fail(). */
#if defined(__GNUC__)
__attribute__((noreturn))
#elif defined(_MSC_VER)
__declspec(noreturn)
#endif
static void fail(const char *msg)
{
    fprintf(stderr, "FAIL: %s\n", msg);
    exit(1);
}

static void must(int cond, const char *msg)
{
    if (!cond)
        fail(msg);
}

typedef struct {
    ch_hfs_file *files;
    size_t n;
    ch_buf ct;
} view;

static void look(view *w, const ch_buf *img)
{
    ch_buf_init(&w->ct);
    ch_hfs_read_fork_buf(&g_v, img, g_v.ct_exts, g_v.ct_fl_sz, &w->ct);
    w->n = ch_hfs_parse_catalog(w->ct.p, w->ct.len, &w->files);
}

static const ch_hfs_file *panel(const view *w, const char *name)
{
    size_t i;
    for (i = 0; i < w->n; i++)
        if (strcmp(w->files[i].name, name) == 0)
            return &w->files[i];
    fail("a file is missing from the catalog");
    /* noreturn: no return statement needed (MSVC C4702) */
}

static void check_done(const ch_buf *img)
{
    view before, after;
    ch_buf old_img;
    size_t r, i;
    ch_buf_init(&old_img);
    ch_buf_put(&old_img, g_before, sizeof g_before);
    look(&before, &old_img);
    look(&after, img);
    must(before.n == after.n && before.n == g_nfiles, "the number of files changed");
    for (i = 0; i < after.n; i++) {
        const ch_hfs_file *a = &after.files[i], *b = &before.files[i];
        size_t rec = (size_t)a->leaf_node * 512u + a->data_off;
        int is_panel = 0;
        for (r = 0; r < PANEL_ICON_ROW_COUNT; r++)
            is_panel |= strcmp(a->name, panel_icon_rows[r].panel) == 0;
        must(strcmp(a->name, b->name) == 0 && a->cnid == b->cnid, "the catalog was reordered");
        if (!is_panel) { /* every other file: record and fork as they were */
            ch_buf fa, fb;
            ch_hfs_read_fork_buf(&g_v, img, a->r_exts, a->r_lg_len, &fa);
            ch_hfs_read_fork_buf(&g_v, &old_img, b->r_exts, b->r_lg_len, &fb);
            must(memcmp(after.ct.p + rec, before.ct.p + rec, 102) == 0, "another file's record changed");
            must(fa.len == fb.len && memcmp(fa.p, fb.p, fa.len) == 0, "another file's fork changed");
            ch_buf_free(&fa);
            ch_buf_free(&fb);
        }
    }
    for (r = 0; r < PANEL_ICON_ROW_COUNT; r++) {
        const panel_icon_row *row = &panel_icon_rows[r];
        const ch_hfs_file *a = panel(&after, row->panel), *b = panel(&before, row->panel);
        size_t rec = (size_t)a->leaf_node * 512u + a->data_off, k;
        ch_buf nf, of, full;
        const uint8_t *data;
        size_t dlen;
        uint16_t was = ch_rd16(before.ct.p + rec + 12), now = ch_rd16(after.ct.p + rec + 12);
        static const char *const icons[6] = {"ICN#", "icl4", "icl8", "ics#", "ics4", "ics8"};
        const uint8_t *iconp[6];
        size_t iconn[6];

        iconp[0] = row->icn, iconn[0] = sizeof row->icn;
        iconp[1] = row->icl4, iconn[1] = sizeof row->icl4;
        iconp[2] = row->icl8, iconn[2] = sizeof row->icl8;
        iconp[3] = row->ics, iconn[3] = sizeof row->ics;
        iconp[4] = row->ics4, iconn[4] = sizeof row->ics4;
        iconp[5] = row->ics8, iconn[5] = sizeof row->ics8;
        must(now == (was | 0x0400u), "the Finder flags are not the old ones with the custom icon bit");
        must(memcmp(after.ct.p + rec + 4, before.ct.p + rec + 4, 8) == 0, "type or creator changed");
        must(a->r_py_len == b->r_py_len && memcmp(a->r_exts, b->r_exts, 12) == 0, "the allocation changed");
        must(a->r_lg_len > b->r_lg_len && a->r_lg_len <= a->r_py_len, "the logical length is wrong");
        must(a->d_lg_len == b->d_lg_len, "the data fork changed");
        for (k = 0; k < 102; k++)
            if (!(k >= 12 && k < 14) && !(k >= 36 && k < 40))
                must(after.ct.p[rec + k] == before.ct.p[rec + k], "the catalog record changed outside the flags and the length");
        ch_hfs_read_fork_buf(&g_v, img, a->r_exts, a->r_lg_len, &nf);
        ch_hfs_read_fork_buf(&g_v, &old_img, b->r_exts, b->r_lg_len, &of);
        ch_stage4b_test_rsrc_parse(nf.p, nf.len); /* the project's own parser */
        must(ch_rsrc_count(nf.p, nf.len, "cfrg", NULL) == 1, "cfrg is gone");
        /* the whole physical fork: nothing after the logical end but zeros */
        ch_hfs_read_fork_buf(&g_v, img, a->r_exts, a->r_py_len, &full);
        for (k = nf.len; k < full.len; k++)
            must(full.p[k] == 0, "the padding is not zero");
        /* every old resource: same bytes */
        {
            static const char *const old_types[3] = {"cfrg", "SIZE", "CpPD"};
            for (k = 0; k < 3; k++) {
                const uint8_t *od, *nd;
                size_t ol, nl;
                int16_t id = k == 0 ? 0 : k == 1 ? -1 : 128;
                int has = ch_rsrc_get(of.p, of.len, old_types[k], id, &od, &ol);
                must(has >= 0, "the old fork is damaged");
                if (has == 1) {
                    must(ch_rsrc_get(nf.p, nf.len, old_types[k], id, &nd, &nl) == 1, "an old resource is gone");
                    must(nl == ol && memcmp(nd, od, ol) == 0, "an old resource changed");
                }
            }
        }
        /* the old data section, byte for byte, is the start of the new one */
        {
            uint32_t odoff = ch_rd32(of.p), odlen = ch_rd32(of.p + 8);
            must(ch_rd32(nf.p) == odoff && memcmp(nf.p + 16, of.p + 16, odoff + odlen - 16) == 0,
                 "the header page or the old data section moved");
            must(ch_rd32(nf.p + 8) > odlen && ch_rd32(nf.p + 4) == odoff + ch_rd32(nf.p + 8) &&
                     nf.len == odoff + ch_rd32(nf.p + 8) + ch_rd32(nf.p + 12),
                 "the new header does not describe the new fork");
        }
        /* the new resources: only the six icons, ID -16455; no signature, BNDL or FREF, no ID 128 */
        must(ch_rsrc_count(nf.p, nf.len, "BNDL", NULL) == 0 && ch_rsrc_count(nf.p, nf.len, "FREF", NULL) == 0 &&
                 ch_rsrc_count(nf.p, nf.len, row->creator, NULL) == 0,
             "a bundle or signature resource was made");
        must((was & 0x2000u) == (now & 0x2000u), "hasBundle changed");
        for (k = 0; k < 6; k++) {
            must(ch_rsrc_get(nf.p, nf.len, icons[k], -16455, &data, &dlen) == 1 && dlen == iconn[k] &&
                     memcmp(data, iconp[k], dlen) == 0,
                 "an icon resource");
            must(ch_rsrc_get(nf.p, nf.len, icons[k], 128, &data, &dlen) == 0, "an icon of ID 128");
            must(ch_rsrc_count(nf.p, nf.len, icons[k], NULL) == 1, "a resource twice");
        }
        ch_buf_free(&nf);
        ch_buf_free(&of);
        ch_buf_free(&full);
    }
}

/* ---- the cases */

static ch_stage4b_inputs g_in;

static void atexit_untouched(void)
{
    if (memcmp(g_work.p, g_before, sizeof g_before) == 0)
        fprintf(stderr, "DISK UNTOUCHED\n");
    else
        fprintf(stderr, "DISK TOUCHED\n");
}

static void start(void)
{
    build_volume();
    memcpy(g_before, g_img, sizeof g_img);
    open_volume();
    memset(&g_in, 0, sizeof g_in);
}

static void run_op(void)
{
    ch_stage4b_test_run_op("panel_icons_install", &g_work, &g_v, &g_in);
}

/* a resource fork with one more resource of the type */
static void fork_with(ch_buf *out, const char *type, int16_t id, int extra)
{
    static const uint8_t cfrg[] = "cfrg-0-data-of-this-test";
    static const uint8_t size[] = "\x58\xE0\x00\x40\x00\x00\x00\x40\x00\x00";
    static const uint8_t one[] = "x";
    ch_resource res[4];
    size_t n = 0;
    memcpy(res[n].type, "cfrg", 4), res[n].id = 0, res[n].data = cfrg, res[n].len = sizeof cfrg - 1, n++;
    memcpy(res[n].type, "SIZE", 4), res[n].id = -1, res[n].data = size, res[n].len = 10, n++;
    memcpy(res[n].type, type, 4), res[n].id = id, res[n].data = one, res[n].len = 1, n++;
    (void)extra;
    ch_rsrc_build(res, n, out);
}

static void set_fork(size_t file, const ch_buf *f)
{
    g_files[file].rsrc.len = 0;
    ch_buf_put(&g_files[file].rsrc, f->p, f->len);
}

static void case_ok(void)
{
    default_files();
    start();
    run_op();
    check_done(&g_work);
}

static void case_twice(void)
{
    uint8_t after_first[IMG];
    default_files();
    start();
    run_op();
    check_done(&g_work);
    memcpy(after_first, g_work.p, IMG);
    memcpy(g_before, g_work.p, IMG); /* what the refusal must leave */
    atexit(atexit_untouched);
    run_op(); /* ch_die: already has */
    fail("the second run was not refused");
}

static int g_with_id = 128;

static void refusal(size_t file, const char *creator, const char *type, const char *with_type, int fork_kind)
{
    ch_buf f;
    default_files();
    if (creator)
        g_files[file].creator = creator;
    if (type)
        g_files[file].type = type;
    if (with_type) {
        fork_with(&f, with_type, (int16_t)(strcmp(with_type, "cfrg") == 0 ? 7 : g_with_id), 0);
        set_fork(file, &f);
        ch_buf_free(&f);
    }
    if (fork_kind == 1) { /* no resource fork */
        g_files[file].rsrc.len = 0;
    } else if (fork_kind == 2) { /* damaged: the map's length is wrong */
        ch_wr32(g_files[file].rsrc.p + 12, ch_rd32(g_files[file].rsrc.p + 12) + 5);
    } else if (fork_kind == 3) { /* one block only: the new fork does not fit */
        g_files[file].blocks = 1;
    }
    start();
    atexit(atexit_untouched);
    run_op();
    fail("the refusal did not happen");
}

static void case_no_panel(void)
{
    default_files();
    g_files[1].name = "Control Strip 2"; /* the row's panel is not there */
    start();
    atexit(atexit_untouched);
    run_op();
    fail("not refused");
}
static void case_missing_last(void)
{
    default_files();
    g_files[6].name = "Apple Menu Options Old";
    start();
    atexit(atexit_untouched);
    run_op();
    fail("not refused");
}
static void case_creator(void) { refusal(0, "CpXX", NULL, NULL, 0); }
static void case_creator_last(void) { refusal(6, "CpXX", NULL, NULL, 0); }
static void case_type(void) { refusal(1, NULL, "TEXT", NULL, 0); }
static void case_has_icn(void) { refusal(3, NULL, NULL, "ICN#", 0); }
static void case_has_icl8(void) { refusal(0, NULL, NULL, "icl8", 0); }
static void case_has_ics4(void) { refusal(1, NULL, NULL, "ics4", 0); }
static void case_has_custom(void)
{
    g_with_id = -16455; /* the ID this operation writes */
    refusal(5, NULL, NULL, "icl4", 0);
}
static void case_has_ics8_last(void) { refusal(6, NULL, NULL, "ics8", 0); }
static void case_no_fork(void) { refusal(0, NULL, NULL, NULL, 1); }
static void case_damaged_fork(void) { refusal(1, NULL, NULL, NULL, 2); }
static void case_no_room(void) { refusal(2, NULL, NULL, NULL, 3); }
static void case_no_room_last(void) { refusal(6, NULL, NULL, NULL, 3); }

static void case_with_cppd_and_names(void)
{
    /* a fork whose resources have names and attributes: the new map keeps the old name list and reference lists */
    default_files();
    {
        static const uint8_t a[] = "AAAA", b[] = "BBBBBB";
        uint8_t *m, *f;
        ch_buf out;
        /* build by hand: type list of 2 types, 2 resources, one name "nm" */
        uint8_t map[28 + 2 + 16 + 24 + 3];
        size_t dlen = 4 + 4 + 4 + 6, mlen = sizeof map;
        ch_buf_init(&out);
        ch_buf_zero(&out, 256);
        ch_wr32(out.p, 256);
        ch_wr32(out.p + 4, (uint32_t)(256 + dlen));
        ch_wr32(out.p + 8, (uint32_t)dlen);
        ch_wr32(out.p + 12, (uint32_t)mlen);
        ch_buf_u32(&out, 4), ch_buf_put(&out, a, 4);
        ch_buf_u32(&out, 6), ch_buf_put(&out, b, 6);
        memset(map, 0, sizeof map);
        memcpy(map, out.p, 16);
        ch_wr16(map + 24, 28);
        ch_wr16(map + 26, 28 + 2 + 16 + 24);
        m = map + 28;
        ch_wr16(m, 1);
        memcpy(m + 2, "cfrg", 4), ch_wr16(m + 6, 0), ch_wr16(m + 8, 2 + 16);
        memcpy(m + 10, "SIZE", 4), ch_wr16(m + 14, 0), ch_wr16(m + 16, 2 + 16 + 12);
        f = m + 18;
        ch_wr16(f, 0), ch_wr16(f + 2, 0), ch_wr32(f + 4, 0x01000000u | 0);
        f += 12;
        ch_wr16(f, (uint16_t)-1), ch_wr16(f + 2, 0), ch_wr32(f + 4, 8);
        map[28 + 2 + 16 + 24] = 2, map[28 + 2 + 16 + 24 + 1] = 'n', map[28 + 2 + 16 + 24 + 2] = 'm';
        ch_buf_put(&out, map, sizeof map);
        set_fork(0, &out);
        ch_buf_free(&out);
    }
    start();
    run_op();
    /* the old resources are kept, with their attribute byte, and the new ones follow */
    {
        view w;
        const ch_hfs_file *a;
        ch_buf nf;
        const uint8_t *data;
        size_t dlen;
        look(&w, &g_work);
        a = panel(&w, "Appearance");
        ch_hfs_read_fork_buf(&g_v, &g_work, a->r_exts, a->r_lg_len, &nf);
        ch_stage4b_test_rsrc_parse(nf.p, nf.len);
        must(ch_rsrc_get(nf.p, nf.len, "cfrg", 0, &data, &dlen) == 1 && dlen == 4 && memcmp(data, "AAAA", 4) == 0,
             "cfrg");
        must(ch_rsrc_get(nf.p, nf.len, "SIZE", -1, &data, &dlen) == 1 && dlen == 6 && memcmp(data, "BBBBBB", 6) == 0,
             "SIZE");
        must(ch_rsrc_get(nf.p, nf.len, "icl8", -16455, &data, &dlen) == 1 && dlen == 1024, "icl8");
        {
            uint32_t doff = ch_rd32(nf.p), moff = ch_rd32(nf.p + 4);
            const uint8_t *map = nf.p + moff;
            uint32_t tl = ch_rd16(map + 24), nl = ch_rd16(map + 26);
            must(ch_rd16(map + tl) == 7, "the type list has 8 entries");
            must(nf.p[moff + nl] == 2 && nf.p[moff + nl + 1] == 'n', "the name list is kept");
            must(map[tl + 2 + 8 * 8 + 4] == 0x01 || (ch_rd32(map + tl + 2 + 8 * 8 + 4) >> 24) == 1,
                 "the attribute byte of cfrg is kept");
            (void)doff;
        }
        ch_buf_free(&nf);
    }
}

static void case_is_last_op(void)
{
    /* the list of rows: eight, in the order of the list, with the creators of the project */
    must(PANEL_ICON_ROW_COUNT == 13, "thirteen rows");
    must(strcmp(panel_icon_rows[0].panel, "Appearance") == 0 && strcmp(panel_icon_rows[0].creator, "CpAp") == 0, "row 0");
    must(strcmp(panel_icon_rows[1].panel, "Control Strip") == 0 && strcmp(panel_icon_rows[1].creator, "CpCS") == 0, "row 1");
    must(strcmp(panel_icon_rows[2].panel, "Extensions Manager") == 0 && strcmp(panel_icon_rows[2].creator, "CpXM") == 0, "row 2");
    must(strcmp(panel_icon_rows[3].panel, "File Exchange") == 0 && strcmp(panel_icon_rows[3].creator, "CpFX") == 0, "row 3");
    must(strcmp(panel_icon_rows[4].panel, "Keyboard") == 0 && strcmp(panel_icon_rows[4].creator, "CpKb") == 0, "row 4");
    must(strcmp(panel_icon_rows[5].panel, "Keychain Access") == 0 && strcmp(panel_icon_rows[5].creator, "CpKC") == 0, "row 5");
    must(strcmp(panel_icon_rows[6].panel, "Apple Menu Options") == 0 && strcmp(panel_icon_rows[6].creator, "CpAM") == 0, "row 6");
    must(strcmp(panel_icon_rows[7].panel, "TCP/IP") == 0 && strcmp(panel_icon_rows[7].creator, "CpTC") == 0, "row 7");
    {
        static const char *const pn[5] = {"Date & Time", "DialAssist", "File Sharing", "File Synchronization", "Speech"};
        static const char *const cr[5] = {"CpDT", "CpDA", "CpFS", "CpSy", "CpSp"};
        int q;
        for (q = 0; q < 5; q++)
            must(strcmp(panel_icon_rows[8 + q].panel, pn[q]) == 0 && strcmp(panel_icon_rows[8 + q].creator, cr[q]) == 0, "row 8 to 12");
    }
    {
        size_t r;
        for (r = 0; r < PANEL_ICON_ROW_COUNT; r++)
            must(strcmp(panel_icon_rows[r].contributor, "a contributor") == 0, "contributor");
    }
}

/* --file-exchange-icon (the LOCAL picture, not in the repository): a missing file and a file that is not the expected
 * picture are refused, the disk untouched. The picture itself is never in a test. */
static void local_icon_refusal(const char *name, const char *content)
{
    static char path[1300];
    default_files();
    start();
    snprintf(path, sizeof path, "%s/%s", g_dir, name);
    if (content && ch_write_file(path, content, strlen(content)) != 0)
        ch_die("cannot write %s", path);
    g_in.file_exchange_icon = path;
    atexit(atexit_untouched);
    run_op();
    fail("not refused");
}
static void case_local_missing(void) { local_icon_refusal("no_such_icon.png", NULL); }
static void case_local_wrong(void) { local_icon_refusal("other_icon.png", "this is not the picture"); }

static const struct {
    const char *name;
    void (*fn)(void);
    const char *message; /* NULL: must succeed; else the refusal's text, and the disk untouched */
} kCases[] = {
    {"rows", case_is_last_op, NULL},
    {"ok", case_ok, NULL},
    {"names_and_attributes", case_with_cppd_and_names, NULL},
    {"twice", case_twice, "already has"},
    {"no_panel", case_no_panel, "the disk has no \"Control Strip\""},
    {"missing_last", case_missing_last, "the disk has no \"Apple Menu Options\""},
    {"wrong_creator", case_creator, "is not an 'APPL' of creator 'CpAp'"},
    {"wrong_creator_last", case_creator_last, "is not an 'APPL' of creator 'CpAM'"},
    {"wrong_type", case_type, "is not an 'APPL' of creator 'CpCS'"},
    {"has_icn", case_has_icn, "already has 'ICN#'"},
    {"has_icl8", case_has_icl8, "already has 'icl8'"},
    {"has_ics4", case_has_ics4, "already has 'ics4'"},
    {"has_custom_icl4", case_has_custom, "already has 'icl4'"},
    {"has_ics8_last", case_has_ics8_last, "already has 'ics8'"},
    {"no_fork", case_no_fork, "has no resource fork"},
    {"damaged_fork", case_damaged_fork, "is damaged; refusing"},
    {"no_room", case_no_room, "are not enough"},
    {"no_room_last", case_no_room_last, "are not enough"},
    {"local_icon_missing", case_local_missing, "--file-exchange-icon: cannot read"},
    {"local_icon_wrong", case_local_wrong, "is not the expected picture"},
};
#define NCASES (sizeof kCases / sizeof kCases[0])

static int run_child(const char *self, const char *name, const char *want)
{
    char cmd[4400], log[1300], *text;
    ch_buf b;
    int rc, ok;
    snprintf(log, sizeof log, "%s/case_%s.log", g_dir, name);
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" \"%s\" --child %s > \"%s\" 2>&1\"", self, g_dir, name, log);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" \"%s\" --child %s > \"%s\" 2>&1", self, g_dir, name, log);
#endif
    rc = system(cmd);
    if (ch_read_file(log, &b) != 0) {
        fprintf(stderr, "FAIL %s: no log\n", name);
        return 0;
    }
    ch_buf_put(&b, "", 1);
    text = (char *)b.p;
    if (want == NULL) {
        ok = rc == 0 && strstr(text, "FAIL") == NULL;
    } else {
        ok = rc != 0 && strstr(text, want) != NULL && strstr(text, "DISK UNTOUCHED") != NULL &&
             strstr(text, "DISK TOUCHED") == NULL && strstr(text, "FAIL") == NULL;
    }
    if (!ok)
        fprintf(stderr, "FAIL %s (exit %d, wanted \"%s\"):\n%s\n", name, rc, want ? want : "success", text);
    ch_buf_free(&b);
    return ok;
}

int main(int argc, char **argv)
{
    size_t i;
    int failures = 0;

    ch_set_progname("test_goldenpatch_panel_icons");
    if (argc < 2) {
        fprintf(stderr, "usage: test_goldenpatch_panel_icons <scratch dir> [--child CASE]\n");
        return 2;
    }
    g_dir = argv[1];
    if (ch_mkdirs(g_dir) != 0)
        ch_die("cannot create %s", g_dir);
    if (argc == 4 && strcmp(argv[2], "--child") == 0) {
        for (i = 0; i < NCASES; i++)
            if (strcmp(kCases[i].name, argv[3]) == 0) {
                kCases[i].fn();
                return 0;
            }
        fprintf(stderr, "no case %s\n", argv[3]);
        return 2;
    }
    for (i = 0; i < NCASES; i++) {
        if (!run_child(argv[0], kCases[i].name, kCases[i].message))
            failures++;
    }
    if (failures) {
        fprintf(stderr, "%d case(s) failed\n", failures);
        return 1;
    }
    printf("test_goldenpatch_panel_icons: %u cases passed\n", (unsigned)NCASES);
    return 0;
}
