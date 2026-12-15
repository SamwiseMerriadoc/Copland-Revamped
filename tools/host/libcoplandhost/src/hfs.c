/* hfs.c — libcoplandhost read-only APM + classic HFS (ADR-0009 Phase 3). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fseeko/ftello */
#endif
#define _FILE_OFFSET_BITS 64

#include "coplandhost/hfs.h"
#include "coplandhost/pef.h" /* ch_macroman_to_utf8 */

#include <stdlib.h>
#include <string.h>

static int seek64(FILE *f, uint64_t off)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

static void read_at(ch_hfs *v, uint64_t off, void *dst, size_t n)
{
    if (off > v->size || v->size - off < n)
        ch_die("image read of %lu bytes at %llu is past the end (%llu bytes)", (unsigned long)n,
               (unsigned long long)off, (unsigned long long)v->size);
    if (seek64(v->f, off) != 0 || fread(dst, 1, n, v->f) != n)
        ch_die("image read of %lu bytes at %llu failed", (unsigned long)n, (unsigned long long)off);
}

void ch_hfs_open(const char *image, ch_hfs *v)
{
    memset(v, 0, sizeof *v);
    v->f = fopen(image, "rb");
    if (!v->f)
        ch_die("cannot open %s", image);
    if (fseek(v->f, 0, SEEK_END) != 0)
        ch_die("cannot size %s", image);
#ifdef _WIN32
    long long sz = _ftelli64(v->f);
#else
    long long sz = (long long)ftello(v->f);
#endif
    if (sz < 0)
        ch_die("cannot size %s", image);
    v->size = (uint64_t)sz;
    uint8_t s0[8];
    if (v->size < 2048)
        ch_die("Missing Apple Device Descriptor Map (ER) at sector 0");
    read_at(v, 0, s0, sizeof s0);
    if (s0[0] != 'E' || s0[1] != 'R')
        ch_die("Missing Apple Device Descriptor Map (ER) at sector 0");
    if (ch_rd16(s0 + 2) != 512)
        ch_die("Unsupported DDM block size %u (expected 512)", (unsigned)ch_rd16(s0 + 2));
    v->ddm_blk_count = ch_rd32(s0 + 4);
    for (unsigned idx = 1; idx < 64; idx++) {
        uint64_t off = (uint64_t)idx * 512;
        if (off + 96 > v->size)
            break;
        uint8_t pm[80];
        read_at(v, off, pm, sizeof pm);
        if (pm[0] != 'P' || pm[1] != 'M')
            continue;
        char ptype[33];
        memcpy(ptype, pm + 48, 32);
        ptype[32] = '\0';
        if (strcmp(ptype, "Apple_HFS") == 0) {
            v->hfs_pm_idx = idx;
            v->hfs_start_sec = ch_rd32(pm + 8);
            v->hfs_part_secs = ch_rd32(pm + 12);
            break;
        }
    }
    if (!v->hfs_pm_idx)
        ch_die("Apple_HFS partition not found in APM");
    v->hfs_base = (uint64_t)v->hfs_start_sec * 512;
    if (v->hfs_base + 1024 + 162 > v->size)
        ch_die("HFS MDB out of image bounds");
    read_at(v, v->hfs_base + 1024, v->mdb, sizeof v->mdb);
    if (v->mdb[0] != 'B' || v->mdb[1] != 'D')
        ch_die("Invalid HFS MDB signature (expected 'BD')");
    v->dr_vbm_st = ch_rd16(v->mdb + 14);
    v->dr_nm_al_blks = ch_rd16(v->mdb + 18);
    v->dr_al_blk_siz = ch_rd32(v->mdb + 20);
    v->dr_al_bl_st = ch_rd16(v->mdb + 28);
    if (v->dr_al_blk_siz < 512 || (v->dr_al_blk_siz & (v->dr_al_blk_siz - 1)) != 0)
        ch_die("Invalid HFS drAlBlkSiz=%u", (unsigned)v->dr_al_blk_siz);
    v->xt_fl_sz = ch_rd32(v->mdb + 130);
    v->ct_fl_sz = ch_rd32(v->mdb + 146);
    for (int i = 0; i < 6; i++) {
        v->xt_exts[i] = ch_rd16(v->mdb + 134 + 2 * i);
        v->ct_exts[i] = ch_rd16(v->mdb + 150 + 2 * i);
    }
    v->ab_base = v->hfs_base + (uint64_t)v->dr_al_bl_st * 512;
}

void ch_hfs_close(ch_hfs *v)
{
    if (v->f)
        fclose(v->f);
    memset(v, 0, sizeof *v);
}

void ch_hfs_read_fork(ch_hfs *v, const uint16_t exts[6], uint32_t length, ch_buf *out)
{
    ch_buf_init(out);
    ch_buf_reserve(out, length);
    uint64_t rem = length;
    for (int i = 0; i < 6; i += 2) {
        uint16_t st = exts[i], cnt = exts[i + 1];
        if (cnt == 0 || rem == 0)
            break;
        uint64_t span = (uint64_t)cnt * v->dr_al_blk_siz;
        uint64_t take = rem < span ? rem : span;
        uint64_t p_off = v->ab_base + (uint64_t)st * v->dr_al_blk_siz;
        if (p_off + take > v->size)
            ch_die("Extent (%u, %u) exceeds image bounds (%llu B)", (unsigned)st, (unsigned)cnt,
                   (unsigned long long)v->size);
        read_at(v, p_off, out->p + out->len, (size_t)take);
        out->len += (size_t)take;
        rem -= take;
    }
    if (rem > 0)
        ch_die("Fork truncated: missing %llu of %u bytes in inline extents", (unsigned long long)rem, (unsigned)length);
}

/* In-memory twin of ch_hfs_read_fork() for images held in a ch_buf rather than an open file
 * (Python read_fork(img, vol, ...) over a bytearray): geometry from v, bytes from img, bounds
 * checked against the buffer. Shared with hfs_expand.c and the goldenpatch b2s apply loop. */
void ch_hfs_read_fork_buf(const ch_hfs *v, const ch_buf *img, const uint16_t exts[6],
                          uint32_t length, ch_buf *out)
{
    ch_buf_init(out);
    ch_buf_reserve(out, length);
    uint64_t rem = length;
    for (int i = 0; i < 6; i += 2) {
        uint16_t st = exts[i], cnt = exts[i + 1];
        if (cnt == 0 || rem == 0)
            break;
        uint64_t span = (uint64_t)cnt * v->dr_al_blk_siz;
        uint64_t take = rem < span ? rem : span;
        uint64_t p_off = v->ab_base + (uint64_t)st * v->dr_al_blk_siz;
        if (p_off + take > img->len)
            ch_die("Extent (%u, %u) exceeds image bounds (%llu B)", (unsigned)st, (unsigned)cnt,
                   (unsigned long long)img->len);
        memcpy(out->p + out->len, img->p + p_off, (size_t)take);
        out->len += (size_t)take;
        rem -= take;
    }
    if (rem > 0)
        ch_die("Fork truncated: missing %llu of %u bytes in inline extents",
               (unsigned long long)rem, (unsigned)length);
}

typedef struct {
    uint32_t id, par;
    char *name;
} dir_rec;

size_t ch_hfs_parse_catalog(const uint8_t *ct, size_t ct_len, ch_hfs_file **out)
{
    if (ct_len < 512 || ct[8] != 0x01)
        ch_die("Invalid Catalog B-tree node 0 header");
    dir_rec *dirs = NULL;
    size_t ndirs = 0;
    ch_hfs_file *files = NULL;
    size_t nfiles = 0;
    for (size_t node_idx = 0; node_idx < ct_len / 512; node_idx++) {
        const uint8_t *node = ct + node_idx * 512;
        if (node[8] != 0xFF)
            continue;
        unsigned num = ch_rd16(node + 10);
        for (unsigned r = 0; r < num; r++) {
            if (512 < 2 * (r + 1))
                break;
            unsigned ro = ch_rd16(node + 512 - 2 * (r + 1));
            if (ro >= 512)
                ch_die("catalog node %lu record %u offset %u out of range", (unsigned long)node_idx, r, ro);
            unsigned klen = node[ro];
            if (klen == 0)
                continue;
            if (ro + 7 > 512 || ro + 7 + node[ro + 6] > 512)
                ch_die("catalog node %lu record %u key out of range", (unsigned long)node_idx, r);
            uint32_t par_id = ch_rd32(node + ro + 2);
            unsigned nlen = node[ro + 6];
            char *name = ch_macroman_to_utf8(node + ro + 7, nlen);
            unsigned doff = ro + 1 + klen + ((1 + klen) % 2);
            if (doff >= 512) {
                free(name);
                continue;
            }
            uint8_t type = node[doff];
            if (type == 1 && doff + 10 <= 512) {
                uint32_t dir_id = ch_rd32(node + doff + 6);
                size_t k;
                for (k = 0; k < ndirs; k++)
                    if (dirs[k].id == dir_id)
                        break;
                if (k == ndirs) {
                    dirs = (dir_rec *)ch_xrealloc(dirs, (ndirs + 1) * sizeof *dirs);
                    ndirs++;
                } else {
                    free(dirs[k].name);
                }
                dirs[k].id = dir_id;
                dirs[k].par = par_id;
                dirs[k].name = name;
            } else if (type == 2 && doff + 98 <= 512) {
                files = (ch_hfs_file *)ch_xrealloc(files, (nfiles + 1) * sizeof *files);
                ch_hfs_file *f = &files[nfiles++];
                memset(f, 0, sizeof *f);
                f->name = name;
                f->par_id = par_id;
                f->cnid = ch_rd32(node + doff + 20);
                f->d_lg_len = ch_rd32(node + doff + 26);
                f->d_py_len = ch_rd32(node + doff + 30);
                f->r_lg_len = ch_rd32(node + doff + 36);
                f->r_py_len = ch_rd32(node + doff + 40);
                for (int i = 0; i < 6; i++) {
                    f->d_exts[i] = ch_rd16(node + doff + 74 + 2 * i);
                    f->r_exts[i] = ch_rd16(node + doff + 86 + 2 * i);
                }
                f->leaf_node = (uint32_t)node_idx;
                f->record_off = ro;
                f->data_off = doff;
            } else {
                free(name);
            }
        }
    }
    /* paths: name, then parent folder names up to (not including) the parent of the root, CNID 1 */
    for (size_t i = 0; i < nfiles; i++) {
        const char *parts[256];
        size_t np = 0;
        parts[np++] = files[i].name;
        uint32_t cur = files[i].par_id;
        uint32_t seen[256];
        size_t nseen = 0;
        while (cur > 1 && np < 256) {
            size_t k;
            for (k = 0; k < ndirs; k++)
                if (dirs[k].id == cur)
                    break;
            if (k == ndirs)
                break;
            int loop = 0;
            for (size_t s = 0; s < nseen; s++)
                loop |= seen[s] == cur;
            if (loop)
                break;
            seen[nseen++] = cur;
            parts[np++] = dirs[k].name;
            cur = dirs[k].par;
        }
        ch_buf p;
        ch_buf_init(&p);
        for (size_t k = np; k-- > 0;) {
            ch_buf_put(&p, parts[k], strlen(parts[k]));
            if (k)
                ch_buf_u8(&p, ':');
        }
        ch_buf_u8(&p, 0);
        files[i].path = (char *)p.p;
    }
    for (size_t k = 0; k < ndirs; k++)
        free(dirs[k].name);
    free(dirs);
    *out = files;
    return nfiles;
}

size_t ch_hfs_catalog(ch_hfs *v, ch_hfs_file **out)
{
    ch_buf ct;
    ch_hfs_read_fork(v, v->ct_exts, v->ct_fl_sz, &ct);
    size_t n = ch_hfs_parse_catalog(ct.p, ct.len, out);
    ch_buf_free(&ct);
    return n;
}

void ch_hfs_free_catalog(ch_hfs_file *files, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        free(files[i].path);
        free(files[i].name);
    }
    free(files);
}

const ch_hfs_file *ch_hfs_find(const ch_hfs_file *files, size_t n, const char *suffix)
{
    size_t sl = strlen(suffix), hits = 0;
    const ch_hfs_file *hit = NULL;
    for (size_t i = 0; i < n; i++) {
        size_t pl = strlen(files[i].path);
        if (pl >= sl && memcmp(files[i].path + pl - sl, suffix, sl) == 0) {
            hits++;
            hit = &files[i];
        }
    }
    if (hits != 1)
        ch_die("Expected 1 HFS file ending in '%s', found %lu", suffix, (unsigned long)hits);
    return hit;
}
