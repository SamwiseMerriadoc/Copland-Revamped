/*
 * pm7100disk — make the Power Macintosh 7100/80 disk image from a pm7500 Copland image.
 *
 *   pm7100disk <pm7500 image> <Mac OS 7.5.5 disk image> <out image>
 *
 * Both inputs are only read. The output is a new file; an existing file is never replaced. The two resources
 * and the disk driver that come from Mac OS 7.5.5 are read from the user's own disk: this program holds no
 * Apple code or data. The files are rewritten inside the image without hfsutils, and they keep their dates,
 * so the same inputs give the same output. See README.md.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fseeko */
#endif
#define _FILE_OFFSET_BITS 64

#include "pm7100.h"

#include "../goldenpatch/hfs_hcopy.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_write.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const pm7100_want wanted[2] = { { { 'i', 't', 'l', 'c' }, 0 }, { { 'K', 'C', 'H', 'R' }, 0 } };

static int file_read_at(void *ctx, uint64_t off, void *dst, size_t n)
{
    FILE *f = (FILE *)ctx;
#ifdef _WIN32
    if (_fseeki64(f, (long long)off, SEEK_SET) != 0)
#else
    if (fseeko(f, (off_t)off, SEEK_SET) != 0)
#endif
        return -1;
    return fread(dst, 1, n, f) == n ? 0 : -1;
}

/* Open the HFS volume of the 7.5.5 disk, read only. ch_hfs_open() is not used: it wants allocation blocks of
 * a power of two, and a large disk formatted by Mac OS has any multiple of 512 bytes. */
static void open_ref(const char *path, const uint8_t *head, size_t head_len, FILE *f, ch_hfs *v)
{
    const uint8_t *m;
    uint8_t pm_mdb[162];
    unsigned i, k;

    memset(v, 0, sizeof *v);
    v->f = f;
    for (i = 1; i < 64 && (size_t)(i + 1u) * PM7100_BLOCK <= head_len; i++) {
        const uint8_t *e = head + (size_t)i * PM7100_BLOCK;
        if (e[0] == 'P' && e[1] == 'M' && memcmp(e + 48, "Apple_HFS", 10) == 0) {
            v->hfs_start_sec = ch_rd32(e + 8);
            v->hfs_part_secs = ch_rd32(e + 12);
            break;
        }
    }
    if (!v->hfs_start_sec)
        ch_die("%s has no Apple_HFS partition", path);
    v->hfs_base = (uint64_t)v->hfs_start_sec * PM7100_BLOCK;
    v->size = v->hfs_base + (uint64_t)v->hfs_part_secs * PM7100_BLOCK;
    if (file_read_at(f, v->hfs_base + 1024, pm_mdb, sizeof pm_mdb) != 0 || pm_mdb[0] != 'B' || pm_mdb[1] != 'D')
        ch_die("%s: the partition holds no HFS volume", path);
    memcpy(v->mdb, pm_mdb, sizeof v->mdb);
    m = v->mdb;
    v->dr_al_blk_siz = ch_rd32(m + 20);
    if (v->dr_al_blk_siz == 0 || v->dr_al_blk_siz % PM7100_BLOCK != 0)
        ch_die("%s: impossible allocation block size", path);
    v->dr_al_bl_st = ch_rd16(m + 28);
    v->ab_base = v->hfs_base + (uint64_t)v->dr_al_bl_st * PM7100_BLOCK;
    v->xt_fl_sz = ch_rd32(m + 130);
    v->ct_fl_sz = ch_rd32(m + 146);
    if (v->xt_fl_sz > 0x4000000u || v->ct_fl_sz > 0x4000000u)
        ch_die("%s: impossible catalog size", path);
    for (k = 0; k < 6; k++) {
        v->xt_exts[k] = ch_rd16(m + 134 + 2 * k);
        v->ct_exts[k] = ch_rd16(m + 150 + 2 * k);
    }
}

/* The resource fork of the System file in the startup folder of the 7.5.5 disk. A fork in more than three
 * pieces goes on in the extents B-tree. */
static void read_ref_system(const char *path, const uint8_t *head, size_t head_len, FILE *f, ch_buf *out)
{
    ch_hfs v;
    ch_hfs_file *files = NULL;
    const ch_hfs_file *sys = NULL;
    ch_buf xt, piece;
    uint16_t ext[6];
    uint32_t blessed, block = 0;
    size_t n, i;

    open_ref(path, head, head_len, f, &v);
    blessed = ch_rd32(v.mdb + 92); /* drFndrInfo[0] */
    n = ch_hfs_catalog(&v, &files);
    for (i = 0; i < n; i++)
        if (files[i].par_id == blessed && strcmp(files[i].name, "System") == 0)
            sys = &files[i];
    if (!sys)
        ch_die("no System file in the startup folder of %s", path);
    if (sys->r_lg_len == 0 || sys->r_lg_len > 0x2000000u)
        ch_die("the System file of %s has an impossible resource fork size", path);
    ch_buf_init(&xt);
    ch_buf_init(out);
    memcpy(ext, sys->r_exts, sizeof ext);
    while (out->len < sys->r_lg_len) {
        uint32_t blocks = (uint32_t)ext[1] + ext[3] + ext[5], left = sys->r_lg_len - (uint32_t)out->len;
        uint64_t room = (uint64_t)blocks * v.dr_al_blk_siz;
        const char *err;
        if (blocks == 0)
            ch_die("the System file of %s has an empty extent", path);
        ch_hfs_read_fork(&v, ext, room < left ? (uint32_t)room : left, &piece);
        ch_buf_put(out, piece.p, piece.len);
        ch_buf_free(&piece);
        block += blocks;
        if (out->len >= sys->r_lg_len)
            break;
        if (!xt.p)
            ch_hfs_read_fork(&v, v.xt_exts, v.xt_fl_sz, &xt);
        err = block > 0xFFFFu ? "the System file is too large"
                              : pm7100_find_extents(xt.p, xt.len, sys->cnid, 0xFF, (uint16_t)block, ext);
        if (err)
            ch_die("%s: %s", path, err);
    }
    ch_buf_free(&xt);
    ch_hfs_free_catalog(files, n);
}

/* The catalog of the image in memory. */
static size_t image_catalog(const ch_hfs *v, const ch_buf *img, ch_buf *ct, ch_hfs_file **files)
{
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, ct);
    return ch_hfs_parse_catalog(ct->p, ct->len, files);
}

typedef const char *(*fork_edit)(const ch_buf *old, const ch_buf *ref, ch_buf *out);

static const char *edit_system(const ch_buf *old, const ch_buf *ref, ch_buf *out)
{
    return pm7100_rsrc_add(old->p, old->len, ref->p, ref->len, wanted, 2, out);
}

static const char *edit_loader(const ch_buf *old, const ch_buf *ref, ch_buf *out)
{
    (void)ref;
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    return pm7100_set_nvram(out->p, out->len);
}

/* Replace the file at suffix by one with an edited resource fork, as `hcopy -m` out and back does: the
 * file is removed and added again. Type, creator and dates stay. */
static void replace_file(ch_buf *img, ch_hfs *v, const char *suffix, fork_edit edit, const ch_buf *ref)
{
    ch_buf ct, data, rsrc, new_rsrc;
    ch_hfs_file *files = NULL;
    const ch_hfs_file *ent;
    ch_hcopy_file f;
    const uint8_t *key, *rec;
    uint8_t type[4], creator[4], *mdb;
    uint32_t writes;
    char name[32];
    const char *err;
    size_t n;

    n = image_catalog(v, img, &ct, &files);
    ent = ch_hfs_find(files, n, suffix);
    if ((size_t)ent->leaf_node * 512 + ent->data_off + 102 > ct.len)
        ch_die("%s: damaged catalog record", suffix);
    key = ct.p + (size_t)ent->leaf_node * 512 + ent->record_off;
    rec = ct.p + (size_t)ent->leaf_node * 512 + ent->data_off;
    if (key[6] == 0 || key[6] > 31)
        ch_die("%s: unexpected catalog key", suffix);
    memcpy(name, key + 7, key[6]);
    name[key[6]] = '\0';
    memcpy(type, rec + 4, 4);
    memcpy(creator, rec + 8, 4);
    memset(&f, 0, sizeof f);
    f.folder_id = ent->par_id;
    f.name = name;
    f.type = type;
    f.creator = creator;
    f.finder_flags = ch_rd16(rec + 12);
    f.cr_dat = ch_rd32(rec + 44);
    f.md_dat = ch_rd32(rec + 48);
    f.label = suffix;
    ch_hfs_read_fork_buf(v, img, ent->d_exts, ent->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, img, ent->r_exts, ent->r_lg_len, &rsrc);
    err = edit(&rsrc, ref, &new_rsrc);
    if (err)
        ch_die("%s: %s", suffix, err);
    f.data = data.p;
    f.data_len = data.len;
    f.rsrc = new_rsrc.p;
    f.rsrc_len = new_rsrc.len;

    ch_hcopy_delete_file_joining(img, v, &ct, ent);
    mdb = img->p + v->hfs_base + 1024;
    writes = ch_rd32(mdb + 70); /* drWrCnt */
    ch_hcopy_add_file(img, v, &f);
    ch_wr32(mdb + 70, writes);  /* removing and adding are one write, as with hcopy */
    memcpy(v->mdb, mdb, sizeof v->mdb);

    ch_hfs_free_catalog(files, n);
    ch_buf_free(&ct);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
    ch_buf_free(&new_rsrc);
}

/* F-28 does not apply to NuBus machines: the kernel-resident early pool goes back to 1 MB + 1 MB. */
static void restore_early_pool(ch_buf *img, ch_hfs *v)
{
    ch_buf ct, mag, ma;
    ch_hfs_file *files = NULL;
    const ch_hfs_file *mag_e, *ma_e;
    const char *err;
    size_t n;

    n = image_catalog(v, img, &ct, &files);
    mag_e = ch_hfs_find(files, n, ":System Libraries:MemAllocatorGlobals");
    ma_e = ch_hfs_find(files, n, ":System Libraries:MemAllocators");
    ch_hfs_read_fork_buf(v, img, mag_e->d_exts, mag_e->d_lg_len, &mag);
    ch_hfs_read_fork_buf(v, img, ma_e->d_exts, ma_e->d_lg_len, &ma);
    err = pm7100_early_pool(mag.p, mag.len, ma.p, ma.len, 1, 1);
    if (err)
        ch_die("%s", err);
    ch_hfs_write_fork(v, img, mag_e->d_exts, mag.p, mag.len);
    ch_hfs_write_fork(v, img, ma_e->d_exts, ma.p, ma.len);
    ch_buf_free(&mag);
    ch_buf_free(&ma);
    ch_buf_free(&ct);
    ch_hfs_free_catalog(files, n);
}

int main(int argc, char **argv)
{
    static uint8_t head[64 * PM7100_BLOCK];
    ch_buf img, system_rsrc;
    ch_hfs v;
    FILE *ref, *out;
    const char *err;
    size_t n_files = 0;

    ch_set_progname("pm7100disk");
    if (argc != 4) {
        fputs("usage: pm7100disk <pm7500 image> <Mac OS 7.5.5 disk image> <out image>\n", stderr);
        return 2;
    }
    if (ch_path_exists(argv[3]))
        ch_die("%s already exists; name a new file", argv[3]);
    if (ch_read_file(argv[1], &img) != 0)
        ch_die("cannot read %s", argv[1]);
    ref = fopen(argv[2], "rb");
    if (!ref)
        ch_die("cannot open %s", argv[2]);
    if (fread(head, 1, sizeof head, ref) != sizeof head)
        ch_die("%s is too short to be a disk image", argv[2]);
    ch_hfs_open(argv[1], &v); /* the volume's geometry; appending partitions does not move it */
    read_ref_system(argv[2], head, sizeof head, ref, &system_rsrc);

    err = pm7100_add_drivers(&img, head, sizeof head, file_read_at, ref);
    if (err)
        ch_die("%s", err);
    fclose(ref);
    replace_file(&img, &v, ":Mac OS Folder:System", edit_system, &system_rsrc);
    replace_file(&img, &v, ":Mac OS Folder:Mac OS Loader", edit_loader, &system_rsrc);
    restore_early_pool(&img, &v);
    err = pm7100_boot_fix(img.p, img.len);
    if (err)
        ch_die("%s", err);
    /* The rewritten files have fork start blocks in their catalog records; goldenpatch's last step clears
     * them, and so does this one. */
    ch_hfs_clear_start_blocks(&v, &img, &n_files);
    ch_hfs_close(&v);

    out = ch_create_new(argv[3]);
    if (!out)
        ch_die("cannot create %s", argv[3]);
    if (fwrite(img.p, 1, img.len, out) != img.len || fclose(out) != 0) {
        remove(argv[3]);
        ch_die("cannot write %s", argv[3]);
    }
    printf("%s: %lu bytes written\n", argv[3], (unsigned long)img.len);
    ch_buf_free(&img);
    ch_buf_free(&system_rsrc);
    return 0;
}
