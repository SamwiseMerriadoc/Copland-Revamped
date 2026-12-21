/* hfs_check.c — libcoplandhost read-only classic HFS consistency check (see hfs_check.h). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fseeko/ftello */
#endif
#define _FILE_OFFSET_BITS 64

#include "coplandhost/hfs_check.h"
#include "coplandhost/buf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NODE 512u
#define MAX_REC 249u

/* ------------------------------------------------------------------ types */

typedef struct {
    uint32_t fabn; /* first file allocation block of this extent */
    uint16_t st, cnt;
} ext_t;

typedef struct {
    ext_t *e;
    size_t n, cap;
} fork_t;

typedef struct { /* one extents-overflow record */
    uint32_t fid;
    uint8_t fork; /* 0x00 data, 0xFF resource */
    uint16_t fabn;
    uint16_t x[6];
    uint8_t used;
} ovf_t;

typedef struct {
    uint32_t id, par;
    uint8_t nlen, name[32];
    uint16_t valence;
    uint32_t kid_files, kid_dirs;
    uint8_t has_thread;
} dir_t;

typedef struct {
    uint32_t id, par;
    uint8_t nlen, name[32];
    uint32_t lg[2], py[2]; /* data, resource */
    uint16_t x[2][6];
} file_t;

typedef struct {
    uint32_t key_par; /* the folder / file the thread belongs to */
    uint32_t par;     /* thdParID */
    uint8_t type;
    uint8_t nlen, name[32];
} thr_t;

typedef struct {
    ch_hfs_check *r;
    ch_hfs_read_fn rd;
    void *ctx;
    uint64_t size, base, part_bytes;
    uint8_t mdb[162];
    uint32_t alsz, nmal, albst, vbmst;
    uint32_t *owner; /* per allocation block: 0 free, else (cnid * 2 + fork) + 1 */
    dir_t *dirs;
    size_t ndirs, capdirs;
    file_t *files;
    size_t nfiles, capfiles;
    thr_t *thr;
    size_t nthr, capthr;
    ovf_t *ovf;
    size_t novf, capovf;
} ck_t;

/* ------------------------------------------------------------------ reporting */

static void add_msg(ch_hfs_check *r, const char *code, const char *fmt, ...)
{
    va_list ap;
    if (r->n_problems >= CH_HFS_CHECK_MAX) {
        r->n_dropped++;
        return;
    }
    if (r->n_problems == r->cap) {
        r->cap = r->cap ? r->cap * 2 : 16;
        r->problems = (ch_hfs_msg *)ch_xrealloc(r->problems, r->cap * sizeof *r->problems);
    }
    ch_hfs_msg *m = &r->problems[r->n_problems++];
    m->code = code;
    va_start(ap, fmt);
    vsnprintf(m->text, sizeof m->text, fmt, ap);
    va_end(ap);
}

#define PROBLEM(ck, code, ...) add_msg((ck)->r, code, __VA_ARGS__)

static void safe_name(const uint8_t *n, unsigned len, char out[40])
{
    unsigned i, o = 0;
    for (i = 0; i < len && o < 36; i++)
        out[o++] = (n[i] >= 32 && n[i] < 127) ? (char)n[i] : '?';
    out[o] = 0;
}

size_t ch_hfs_check_total(const ch_hfs_check *r) { return r->n_problems + r->n_dropped; }

void ch_hfs_check_free(ch_hfs_check *r)
{
    free(r->problems);
    memset(r, 0, sizeof *r);
}

static void *grow(void *p, size_t *cap, size_t n, size_t elt)
{
    if (n < *cap)
        return p;
    *cap = *cap ? *cap * 2 : 64;
    return ch_xrealloc(p, *cap * elt);
}

/* ------------------------------------------------------------------ low-level reads */

static int rd_ok(ck_t *c, uint64_t off, void *dst, size_t n)
{
    if (off > c->size || c->size - off < n)
        return -1;
    return c->rd(c->ctx, off, dst, n);
}

static uint64_t blk_off(const ck_t *c, uint32_t blk) { return c->base + (uint64_t)c->albst * 512 + (uint64_t)blk * c->alsz; }

static void fork_add(fork_t *f, uint32_t fabn, uint16_t st, uint16_t cnt)
{
    if (f->n == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 8;
        f->e = (ext_t *)ch_xrealloc(f->e, f->cap * sizeof *f->e);
    }
    f->e[f->n].fabn = fabn;
    f->e[f->n].st = st;
    f->e[f->n].cnt = cnt;
    f->n++;
}

static uint32_t fork_blocks(const fork_t *f)
{
    uint32_t t = 0;
    size_t i;
    for (i = 0; i < f->n; i++)
        t += f->e[i].cnt;
    return t;
}

/* Read up to len bytes of a fork (stops at the first unreadable extent). Returns bytes read. */
static size_t fork_read(ck_t *c, const fork_t *f, size_t len, ch_buf *out)
{
    size_t i, got = 0;
    ch_buf_init(out);
    for (i = 0; i < f->n && got < len; i++) {
        uint64_t span = (uint64_t)f->e[i].cnt * c->alsz;
        size_t take = span < len - got ? (size_t)span : len - got;
        if ((uint64_t)f->e[i].st + f->e[i].cnt > c->nmal)
            break;
        ch_buf_reserve(out, take);
        if (rd_ok(c, blk_off(c, f->e[i].st), out->p + out->len, take) != 0)
            break;
        out->len += take;
        got += take;
    }
    return got;
}

/* ------------------------------------------------------------------ claims */

static uint32_t owner_code(uint32_t cnid, int rsrc) { return cnid * 2u + (rsrc ? 1u : 0u) + 1u; }

static void who(const ck_t *c, uint32_t code, char *out, size_t n)
{
    uint32_t cnid = (code - 1) / 2;
    int rsrc = (int)((code - 1) & 1);
    size_t i;
    char nm[40];
    const char *fk = rsrc ? "resource fork" : "data fork";
    if (cnid == 3) {
        snprintf(out, n, "the extents B-tree file");
        return;
    }
    if (cnid == 4) {
        snprintf(out, n, "the catalog B-tree file");
        return;
    }
    if (cnid == 5) {
        snprintf(out, n, "the bad-block file");
        return;
    }
    for (i = 0; i < c->nfiles; i++)
        if (c->files[i].id == cnid) {
            safe_name(c->files[i].name, c->files[i].nlen, nm);
            snprintf(out, n, "the %s of \"%s\" (CNID %lu)", fk, nm, (unsigned long)cnid);
            return;
        }
    snprintf(out, n, "the %s of CNID %lu", fk, (unsigned long)cnid);
}

static void claim(ck_t *c, uint32_t code, uint16_t st, uint16_t cnt)
{
    uint32_t b, overlap = 0, first = 0, other = 0;
    char a[120], bname[120];
    if (cnt == 0)
        return;
    if ((uint32_t)st + cnt > c->nmal) {
        who(c, code, a, sizeof a);
        PROBLEM(c, "extent-range", "An extent of %s (blocks %u to %u) lies outside the volume (%u allocation blocks).",
                a, (unsigned)st, (unsigned)st + cnt - 1u, (unsigned)c->nmal);
        return;
    }
    for (b = st; b < (uint32_t)st + cnt; b++) {
        if (c->owner[b]) {
            if (!overlap) {
                first = b;
                other = c->owner[b];
            }
            overlap++;
        } else
            c->owner[b] = code;
    }
    if (overlap) {
        who(c, code, a, sizeof a);
        who(c, other, bname, sizeof bname);
        PROBLEM(c, "extent-overlap",
                "%s and %s claim the same allocation blocks (%u shared, first is block %u).", a, bname,
                (unsigned)overlap, (unsigned)first);
    }
}

/* ------------------------------------------------------------------ key comparison */

static uint8_t fold(uint8_t ch)
{
    static const struct { uint8_t lo, up; } m[] = {
        {0x87, 0xE7}, {0x88, 0xCB}, {0x89, 0xE5}, {0x8A, 0x80}, {0x8B, 0xCC}, {0x8C, 0x81}, {0x8D, 0x82},
        {0x8E, 0x83}, {0x8F, 0xE9}, {0x90, 0xE6}, {0x91, 0xE8}, {0x92, 0xEA}, {0x93, 0xED}, {0x94, 0xEB},
        {0x95, 0xEC}, {0x96, 0x84}, {0x97, 0xEE}, {0x98, 0xF1}, {0x99, 0xEF}, {0x9A, 0x85}, {0x9B, 0xCD},
        {0x9C, 0xF2}, {0x9D, 0xF4}, {0x9E, 0xF3}, {0x9F, 0x86}, {0xBE, 0xAE}, {0xBF, 0xAF}, {0xCF, 0xCE},
        {0xD8, 0xD9}};
    size_t i;
    if (ch >= 'a' && ch <= 'z')
        return (uint8_t)(ch - 32);
    if (ch >= 0x80)
        for (i = 0; i < sizeof m / sizeof m[0]; i++)
            if (m[i].lo == ch)
                return m[i].up;
    return ch;
}

/* a, b point at the key length byte. *unsure is set when the order was decided by a Mac Roman high byte. */
static int cmp_cat(const uint8_t *a, const uint8_t *b, int *unsure)
{
    uint32_t pa = ch_rd32(a + 2), pb = ch_rd32(b + 2);
    unsigned na = a[6], nb = b[6], i, n = na < nb ? na : nb;
    if (pa != pb)
        return pa < pb ? -1 : 1;
    for (i = 0; i < n; i++) {
        uint8_t x = fold(a[7 + i]), y = fold(b[7 + i]);
        if (x != y) {
            if (x >= 0x80 || y >= 0x80)
                *unsure = 1;
            return x < y ? -1 : 1;
        }
    }
    return na == nb ? 0 : (na < nb ? -1 : 1);
}

static int cmp_ext(const uint8_t *a, const uint8_t *b, int *unsure)
{
    uint32_t fa = ch_rd32(a + 2), fb = ch_rd32(b + 2);
    (void)unsure;
    if (fa != fb)
        return fa < fb ? -1 : 1;
    if (a[1] != b[1])
        return a[1] < b[1] ? -1 : 1;
    {
        unsigned xa = ch_rd16(a + 6), xb = ch_rd16(b + 6);
        return xa == xb ? 0 : (xa < xb ? -1 : 1);
    }
}

/* ------------------------------------------------------------------ B-tree walker */

typedef struct {
    ck_t *c;
    const char *tname;
    const uint8_t *buf;
    uint32_t nnodes;
    int is_cat;
    int (*cmp)(const uint8_t *, const uint8_t *, int *);
    unsigned min_klen;
    uint8_t *seen;
    const uint8_t *map; /* used-node bitmap */
    size_t map_bits;
    uint32_t *leaves;
    size_t nleaves, capleaves;
    uint32_t nleaf_recs, nvisited;
    const uint8_t *prev_leaf_key;
    uint32_t depth;
} walk_t;

static int node_used(const walk_t *w, uint32_t i) { return i < w->map_bits && (w->map[i >> 3] & (0x80u >> (i & 7))); }

/* Descriptor and record offset table. offs gets n+1 entries. Returns 1 when sane. */
static int check_node(walk_t *w, uint32_t idx, const uint8_t *n, unsigned *nrec, unsigned *offs)
{
    unsigned num = ch_rd16(n + 10), i;
    if (num > MAX_REC) {
        PROBLEM(w->c, "node-records", "%s node %lu claims %u records, more than fit in a node.", w->tname,
                (unsigned long)idx, num);
        return 0;
    }
    for (i = 0; i <= num; i++)
        offs[i] = ch_rd16(n + NODE - 2 * (i + 1));
    if (offs[0] != 14) {
        PROBLEM(w->c, "node-offsets", "%s node %lu: the first record does not start at byte 14.", w->tname,
                (unsigned long)idx);
        return 0;
    }
    for (i = 0; i < num; i++)
        if (offs[i + 1] <= offs[i]) {
            PROBLEM(w->c, "node-offsets", "%s node %lu: record offsets are not ascending (record %u).", w->tname,
                    (unsigned long)idx, i);
            return 0;
        }
    if (offs[num] > NODE - 2 * (num + 1)) {
        PROBLEM(w->c, "node-offsets", "%s node %lu: record data runs into the offset table.", w->tname,
                (unsigned long)idx);
        return 0;
    }
    *nrec = num;
    return 1;
}

/* Is the key of record i well-formed inside its record? */
static int key_ok(walk_t *w, uint32_t idx, const uint8_t *rec, unsigned reclen, unsigned i)
{
    unsigned klen = rec[0];
    if (klen < w->min_klen || 1 + klen > reclen) {
        PROBLEM(w->c, "key-length", "%s node %lu record %u has a bad key length (%u).", w->tname, (unsigned long)idx, i,
                klen);
        return 0;
    }
    if (w->is_cat && 6u + rec[6] > klen) {
        PROBLEM(w->c, "key-length", "%s node %lu record %u: the name does not fit its key.", w->tname,
                (unsigned long)idx, i);
        return 0;
    }
    if (w->is_cat && rec[6] > 31) {
        PROBLEM(w->c, "key-length", "%s node %lu record %u: name longer than 31 characters.", w->tname,
                (unsigned long)idx, i);
        return 0;
    }
    return 1;
}

static void cat_record(ck_t *c, uint32_t node, unsigned i, const uint8_t *rec, unsigned reclen);
static void ext_record(ck_t *c, uint32_t node, unsigned i, const uint8_t *rec, unsigned reclen);

static void visit(walk_t *w, uint32_t idx, unsigned height, const uint8_t *parent_key, int depth_guard)
{
    const uint8_t *n;
    unsigned offs[MAX_REC + 1], num, i, kind, h;
    const uint8_t *prev = NULL;
    int unsure;
    if (idx == 0 || idx >= w->nnodes) {
        PROBLEM(w->c, "node-range", "%s tree points at node %lu, outside the tree (%lu nodes).", w->tname,
                (unsigned long)idx, (unsigned long)w->nnodes);
        return;
    }
    if (depth_guard > 20) {
        PROBLEM(w->c, "tree-depth", "%s tree is deeper than 20 levels.", w->tname);
        return;
    }
    if (w->seen[idx]) {
        PROBLEM(w->c, "node-twice", "%s node %lu is reached more than once.", w->tname, (unsigned long)idx);
        return;
    }
    w->seen[idx] = 1;
    w->nvisited++;
    if (!node_used(w, idx))
        PROBLEM(w->c, "node-map", "%s node %lu is in use but marked free in the node map.", w->tname, (unsigned long)idx);
    n = w->buf + (size_t)idx * NODE;
    kind = n[8];
    h = n[9];
    if (height == 0)
        height = h; /* root: its own height defines the tree */
    if (h != height) {
        PROBLEM(w->c, "node-height", "%s node %lu has height %u, expected %u.", w->tname, (unsigned long)idx, h, height);
        return;
    }
    if (!((height == 1 && kind == 0xFF) || (height > 1 && kind == 0x00))) {
        PROBLEM(w->c, "node-kind", "%s node %lu has type %u, wrong for height %u.", w->tname, (unsigned long)idx, kind,
                height);
        return;
    }
    if (idx == 0 || !check_node(w, idx, n, &num, offs))
        return;
    w->c->r->n_btree_nodes++;
    if (parent_key && num > 0 && key_ok(w, idx, n + offs[0], offs[1] - offs[0], 0)) {
        unsure = 0;
        if (w->cmp(n + offs[0], parent_key, &unsure) < 0 && !unsure)
            PROBLEM(w->c, "index-key", "%s node %lu: its first key is below the key in its parent index.", w->tname,
                    (unsigned long)idx);
    }
    if (kind == 0xFF) {
        w->leaves = (uint32_t *)grow(w->leaves, &w->capleaves, w->nleaves, sizeof *w->leaves);
        w->leaves[w->nleaves++] = idx;
        for (i = 0; i < num; i++) {
            const uint8_t *rec = n + offs[i];
            unsigned reclen = offs[i + 1] - offs[i];
            w->nleaf_recs++;
            if (!key_ok(w, idx, rec, reclen, i))
                continue;
            unsure = 0;
            if (w->prev_leaf_key) {
                int cm = w->cmp(w->prev_leaf_key, rec, &unsure);
                if (cm >= 0 && !(unsure && cm > 0))
                    PROBLEM(w->c, cm == 0 ? "key-duplicate" : "key-order",
                            "%s node %lu record %u: keys are %s.", w->tname, (unsigned long)idx, i,
                            cm == 0 ? "duplicated" : "not in ascending order");
            }
            w->prev_leaf_key = rec;
            if (w->is_cat)
                cat_record(w->c, idx, i, rec, reclen);
            else
                ext_record(w->c, idx, i, rec, reclen);
        }
    } else {
        for (i = 0; i < num; i++) {
            const uint8_t *rec = n + offs[i];
            unsigned reclen = offs[i + 1] - offs[i], doff;
            if (!key_ok(w, idx, rec, reclen, i))
                continue;
            doff = 1 + rec[0] + ((1 + rec[0]) & 1);
            if (doff + 4 > reclen) {
                PROBLEM(w->c, "index-record", "%s node %lu record %u has no child pointer.", w->tname,
                        (unsigned long)idx, i);
                continue;
            }
            if (prev) {
                unsure = 0;
                if (w->cmp(prev, rec, &unsure) >= 0 && !unsure)
                    PROBLEM(w->c, "key-order", "%s index node %lu record %u: keys are not in ascending order.",
                            w->tname, (unsigned long)idx, i);
            }
            prev = rec;
            visit(w, ch_rd32(rec + doff), height - 1, rec, depth_guard + 1);
        }
    }
}

/* Walk one B-tree held in tbuf. Returns 0 when the structure was usable. */
static int walk_tree(ck_t *c, const char *tname, int is_cat, const uint8_t *tbuf, size_t tlen)
{
    walk_t w;
    unsigned offs[MAX_REC + 1], num, i;
    uint32_t depth, root, nrecs, fnode, lnode, nnodes, nfree, used_bits = 0, reach;
    const uint8_t *n0 = tbuf;
    memset(&w, 0, sizeof w);
    w.c = c;
    w.tname = tname;
    w.buf = tbuf;
    w.is_cat = is_cat;
    w.cmp = is_cat ? cmp_cat : cmp_ext;
    w.min_klen = is_cat ? 6 : 7;
    if (tlen < NODE || n0[8] != 0x01) {
        PROBLEM(c, "btree-header", "The %s tree has no valid header node.", tname);
        return -1;
    }
    depth = ch_rd16(n0 + 14);
    root = ch_rd32(n0 + 16);
    nrecs = ch_rd32(n0 + 20);
    fnode = ch_rd32(n0 + 24);
    lnode = ch_rd32(n0 + 28);
    if (ch_rd16(n0 + 32) != NODE) {
        PROBLEM(c, "btree-header", "The %s tree's node size is %u, not 512.", tname, (unsigned)ch_rd16(n0 + 32));
        return -1;
    }
    nnodes = ch_rd32(n0 + 36);
    nfree = ch_rd32(n0 + 40);
    if ((uint64_t)nnodes * NODE > tlen) {
        PROBLEM(c, "btree-header", "The %s tree claims %lu nodes but its file holds only %lu.", tname,
                (unsigned long)nnodes, (unsigned long)(tlen / NODE));
        nnodes = (uint32_t)(tlen / NODE);
    }
    if (nnodes == 0 || nfree > nnodes) {
        PROBLEM(c, "btree-header", "The %s tree's free-node count (%lu) is more than its node count (%lu).", tname,
                (unsigned long)nfree, (unsigned long)nnodes);
        return -1;
    }
    w.nnodes = nnodes;
    if (!check_node(&w, 0, n0, &num, offs))
        return -1;
    if (num != 3)
        PROBLEM(c, "btree-header", "The %s tree's header node has %u records, expected 3.", tname, num);
    /* node map: the header's map record, then any map nodes along the forward links */
    {
        uint8_t *map = (uint8_t *)ch_xmalloc(((size_t)nnodes + 7) / 8 + NODE * 8);
        size_t nbytes = 0;
        uint32_t link = ch_rd32(n0), guard = 0;
        if (num >= 3 && offs[3] > offs[2]) {
            memcpy(map, n0 + offs[2], offs[3] - offs[2]);
            nbytes = offs[3] - offs[2];
        }
        while (link != 0 && guard++ < 64) {
            unsigned moffs[MAX_REC + 1], mnum;
            const uint8_t *mn;
            if (link >= nnodes || nbytes + NODE > ((size_t)nnodes + 7) / 8 + NODE * 8)
                break;
            mn = tbuf + (size_t)link * NODE;
            if (mn[8] != 2 || !check_node(&w, link, mn, &mnum, moffs) || mnum < 1)
                break;
            memcpy(map + nbytes, mn + moffs[0], moffs[1] - moffs[0]);
            nbytes += moffs[1] - moffs[0];
            w.nvisited++;
            link = ch_rd32(mn);
        }
        w.map = map;
        w.map_bits = nbytes * 8;
        if (w.map_bits < nnodes)
            PROBLEM(c, "node-map", "The %s tree's node map covers only %lu of its %lu nodes.", tname,
                    (unsigned long)w.map_bits, (unsigned long)nnodes);
    }
    for (i = 0; i < nnodes && i < w.map_bits; i++)
        if (node_used(&w, i))
            used_bits++;
    if (!node_used(&w, 0))
        PROBLEM(c, "node-map", "The %s tree's header node is marked free in its own node map.", tname);
    if (used_bits != nnodes - nfree && w.map_bits >= nnodes)
        PROBLEM(c, "btree-free", "The %s tree's node map shows %lu nodes in use, but its header says %lu (%lu of %lu free).",
                tname, (unsigned long)used_bits, (unsigned long)(nnodes - nfree), (unsigned long)nfree,
                (unsigned long)nnodes);
    w.seen = (uint8_t *)ch_xmalloc(nnodes);
    memset(w.seen, 0, nnodes);
    w.depth = depth;
    if (depth == 0 || root == 0) {
        if (depth != 0 || root != 0 || nrecs != 0 || fnode != 0 || lnode != 0)
            PROBLEM(c, "btree-header", "The %s tree is empty but its header still names a root or leaves.", tname);
    } else {
        unsigned rootheight;
        if (root >= nnodes) {
            PROBLEM(c, "btree-header", "The %s tree's root node %lu is outside the tree.", tname, (unsigned long)root);
        } else {
            rootheight = tbuf[(size_t)root * NODE + 9];
            if (rootheight != depth)
                PROBLEM(c, "btree-header", "The %s tree's depth is %lu but its root node has height %u.", tname,
                        (unsigned long)depth, rootheight);
            visit(&w, root, rootheight, NULL, 0);
        }
        /* leaf chain */
        if (w.nleaves == 0 || fnode != w.leaves[0])
            PROBLEM(c, "leaf-link", "The %s tree's first-leaf pointer (%lu) is not its first leaf.", tname, (unsigned long)fnode);
        if (w.nleaves == 0 || lnode != w.leaves[w.nleaves - 1])
            PROBLEM(c, "leaf-link", "The %s tree's last-leaf pointer (%lu) is not its last leaf.", tname, (unsigned long)lnode);
        for (i = 0; i < w.nleaves; i++) {
            const uint8_t *ln = tbuf + (size_t)w.leaves[i] * NODE;
            uint32_t want_f = i + 1 < w.nleaves ? w.leaves[i + 1] : 0, want_b = i ? w.leaves[i - 1] : 0;
            if (ch_rd32(ln) != want_f)
                PROBLEM(c, "leaf-link", "%s leaf node %lu: forward link is %lu, expected %lu.", tname,
                        (unsigned long)w.leaves[i], (unsigned long)ch_rd32(ln), (unsigned long)want_f);
            if (ch_rd32(ln + 4) != want_b)
                PROBLEM(c, "leaf-link", "%s leaf node %lu: backward link is %lu, expected %lu.", tname,
                        (unsigned long)w.leaves[i], (unsigned long)ch_rd32(ln + 4), (unsigned long)want_b);
        }
        if (w.nleaf_recs != nrecs)
            PROBLEM(c, "leaf-count", "The %s tree's header says %lu leaf records, but %lu are present.", tname,
                    (unsigned long)nrecs, (unsigned long)w.nleaf_recs);
    }
    reach = w.nvisited + 1; /* + header */
    if (w.map_bits >= nnodes && reach != used_bits)
        PROBLEM(c, "node-map", "The %s tree has %lu reachable nodes but its node map marks %lu as used.", tname,
                (unsigned long)reach, (unsigned long)used_bits);
    free((void *)w.map);
    free(w.seen);
    free(w.leaves);
    return 0;
}

/* ------------------------------------------------------------------ record collectors */

static void ext_record(ck_t *c, uint32_t node, unsigned i, const uint8_t *rec, unsigned reclen)
{
    unsigned doff = 1 + rec[0] + ((1 + rec[0]) & 1), k;
    ovf_t *o;
    if (doff + 12 > reclen) {
        PROBLEM(c, "extents-record", "Extents tree node %lu record %u is too short.", (unsigned long)node, i);
        return;
    }
    c->ovf = (ovf_t *)grow(c->ovf, &c->capovf, c->novf, sizeof *c->ovf);
    o = &c->ovf[c->novf++];
    o->fork = rec[1];
    o->fid = ch_rd32(rec + 2);
    o->fabn = ch_rd16(rec + 6);
    o->used = 0;
    for (k = 0; k < 6; k++)
        o->x[k] = ch_rd16(rec + doff + 2 * k);
}

static void cat_record(ck_t *c, uint32_t node, unsigned i, const uint8_t *rec, unsigned reclen)
{
    unsigned klen = rec[0], doff = 1 + klen + ((1 + klen) & 1), nlen = rec[6], dl, k;
    uint32_t par = ch_rd32(rec + 2);
    const uint8_t *d;
    uint8_t type;
    if (doff + 2 > reclen) {
        PROBLEM(c, "catalog-record", "Catalog node %lu record %u has no data.", (unsigned long)node, i);
        return;
    }
    d = rec + doff;
    dl = reclen - doff;
    type = d[0];
    if (type == 1) {
        dir_t *x;
        if (dl < 70) {
            PROBLEM(c, "catalog-record", "Catalog node %lu record %u: folder record is too short.", (unsigned long)node, i);
            return;
        }
        c->dirs = (dir_t *)grow(c->dirs, &c->capdirs, c->ndirs, sizeof *c->dirs);
        x = &c->dirs[c->ndirs++];
        memset(x, 0, sizeof *x);
        x->id = ch_rd32(d + 6);
        x->par = par;
        x->valence = ch_rd16(d + 4);
        x->nlen = (uint8_t)nlen;
        memcpy(x->name, rec + 7, nlen);
    } else if (type == 2) {
        file_t *x;
        if (dl < 102) {
            PROBLEM(c, "catalog-record", "Catalog node %lu record %u: file record is too short.", (unsigned long)node, i);
            return;
        }
        c->files = (file_t *)grow(c->files, &c->capfiles, c->nfiles, sizeof *c->files);
        x = &c->files[c->nfiles++];
        memset(x, 0, sizeof *x);
        x->id = ch_rd32(d + 20);
        x->par = par;
        x->nlen = (uint8_t)nlen;
        memcpy(x->name, rec + 7, nlen);
        x->lg[0] = ch_rd32(d + 26);
        x->py[0] = ch_rd32(d + 30);
        x->lg[1] = ch_rd32(d + 36);
        x->py[1] = ch_rd32(d + 40);
        for (k = 0; k < 6; k++) {
            x->x[0][k] = ch_rd16(d + 74 + 2 * k);
            x->x[1][k] = ch_rd16(d + 86 + 2 * k);
        }
        if (d[24] || d[25] || d[34] || d[35])
            c->r->n_start_block_recs++;
    } else if (type == 3 || type == 4) {
        thr_t *x;
        unsigned tn;
        if (dl < 15 || (tn = d[14]) > 31 || 15 + tn > dl) {
            PROBLEM(c, "catalog-record", "Catalog node %lu record %u: thread record is malformed.", (unsigned long)node, i);
            return;
        }
        c->thr = (thr_t *)grow(c->thr, &c->capthr, c->nthr, sizeof *c->thr);
        x = &c->thr[c->nthr++];
        memset(x, 0, sizeof *x);
        x->key_par = par;
        x->type = type;
        x->par = ch_rd32(d + 10);
        x->nlen = (uint8_t)tn;
        memcpy(x->name, d + 15, tn);
        if (nlen != 0)
            PROBLEM(c, "catalog-record", "Catalog node %lu record %u: a thread record has a name in its key.",
                    (unsigned long)node, i);
    } else {
        PROBLEM(c, "catalog-record", "Catalog node %lu record %u has unknown record type %u.", (unsigned long)node, i, type);
    }
}

/* ------------------------------------------------------------------ fork assembly */

static int ovf_cmp(const void *a, const void *b)
{
    const ovf_t *x = (const ovf_t *)a, *y = (const ovf_t *)b;
    if (x->fid != y->fid)
        return x->fid < y->fid ? -1 : 1;
    if (x->fork != y->fork)
        return x->fork < y->fork ? -1 : 1;
    return x->fabn == y->fabn ? 0 : (x->fabn < y->fabn ? -1 : 1);
}

/* Inline extents, then the overflow records that continue the fork. Claims nothing. */
static void fork_collect(ck_t *c, uint32_t cnid, int rsrc, const uint16_t x[6], fork_t *f, uint32_t cnid_for_msg)
{
    uint32_t fabn = 0;
    unsigned k;
    ovf_t key, *hit;
    (void)cnid_for_msg;
    memset(f, 0, sizeof *f);
    for (k = 0; k < 6; k += 2) {
        if (x[k + 1] == 0)
            break;
        fork_add(f, fabn, x[k], x[k + 1]);
        fabn += x[k + 1];
    }
    if (k < 6 && cnid != 5)
        return; /* a short inline list has no overflow (the bad-block file is all overflow) */
    for (;;) {
        key.fid = cnid;
        key.fork = rsrc ? 0xFF : 0x00;
        key.fabn = (uint16_t)fabn;
        if (fabn > 0xFFFF || !c->novf)
            break;
        hit = (ovf_t *)bsearch(&key, c->ovf, c->novf, sizeof *c->ovf, ovf_cmp);
        if (!hit)
            break;
        hit->used = 1;
        for (k = 0; k < 6; k += 2) {
            if (hit->x[k + 1] == 0)
                break;
            fork_add(f, fabn, hit->x[k], hit->x[k + 1]);
            fabn += hit->x[k + 1];
        }
    }
}

static void claim_fork(ck_t *c, uint32_t cnid, int rsrc, const fork_t *f)
{
    size_t i;
    for (i = 0; i < f->n; i++)
        claim(c, owner_code(cnid, rsrc), f->e[i].st, f->e[i].cnt);
}

/* ------------------------------------------------------------------ volume */

static int dir_cmp(const void *a, const void *b)
{
    uint32_t x = ((const dir_t *)a)->id, y = ((const dir_t *)b)->id;
    return x == y ? 0 : (x < y ? -1 : 1);
}

static dir_t *find_dir(ck_t *c, uint32_t id)
{
    dir_t key;
    key.id = id;
    return (dir_t *)bsearch(&key, c->dirs, c->ndirs, sizeof *c->dirs, dir_cmp);
}

static int file_id_cmp(const void *a, const void *b)
{
    uint32_t x = ((const file_t *)a)->id, y = ((const file_t *)b)->id;
    return x == y ? 0 : (x < y ? -1 : 1);
}

static void check_catalog_content(ck_t *c)
{
    size_t i, nfiles_root = 0, ndirs_root = 0;
    uint32_t nxt = ch_rd32(c->mdb + 30);
    qsort(c->dirs, c->ndirs, sizeof *c->dirs, dir_cmp);
    for (i = 1; i < c->ndirs; i++)
        if (c->dirs[i].id == c->dirs[i - 1].id)
            PROBLEM(c, "cnid-twice", "Folder ID %lu appears in two catalog records.", (unsigned long)c->dirs[i].id);
    {
        file_t *tmp = (file_t *)ch_xmalloc(c->nfiles * sizeof *tmp + 1);
        memcpy(tmp, c->files, c->nfiles * sizeof *tmp);
        qsort(tmp, c->nfiles, sizeof *tmp, file_id_cmp);
        for (i = 1; i < c->nfiles; i++)
            if (tmp[i].id == tmp[i - 1].id)
                PROBLEM(c, "cnid-twice", "File ID %lu appears in two catalog records.", (unsigned long)tmp[i].id);
        for (i = 0; i < c->nfiles; i++)
            if (find_dir(c, tmp[i].id))
                PROBLEM(c, "cnid-twice", "ID %lu is used by both a file and a folder.", (unsigned long)tmp[i].id);
        free(tmp);
    }
    c->r->n_files = (uint32_t)c->nfiles;
    c->r->n_folders = (uint32_t)c->ndirs;
    /* parents and valences */
    for (i = 0; i < c->nfiles; i++) {
        dir_t *p = find_dir(c, c->files[i].par);
        char nm[40];
        if (!p) {
            safe_name(c->files[i].name, c->files[i].nlen, nm);
            PROBLEM(c, "orphan", "File \"%s\" (CNID %lu) sits in folder %lu, which does not exist.", nm,
                    (unsigned long)c->files[i].id, (unsigned long)c->files[i].par);
        } else
            p->kid_files++;
        if (c->files[i].par == 2)
            nfiles_root++;
        if (c->files[i].id >= nxt && c->files[i].id != 0)
            PROBLEM(c, "cnid-next", "File ID %lu is not below the volume's next free ID (%lu).",
                    (unsigned long)c->files[i].id, (unsigned long)nxt);
    }
    for (i = 0; i < c->ndirs; i++) {
        dir_t *d = &c->dirs[i], *p;
        char nm[40];
        safe_name(d->name, d->nlen, nm);
        if (d->id == 2) {
            if (d->par != 1)
                PROBLEM(c, "root-folder", "The root folder's parent is %lu, not 1.", (unsigned long)d->par);
            continue;
        }
        if (d->id < 16)
            PROBLEM(c, "cnid-reserved", "Folder \"%s\" uses the reserved ID %lu.", nm, (unsigned long)d->id);
        if (d->id >= nxt)
            PROBLEM(c, "cnid-next", "Folder ID %lu is not below the volume's next free ID (%lu).", (unsigned long)d->id,
                    (unsigned long)nxt);
        p = find_dir(c, d->par);
        if (!p)
            PROBLEM(c, "orphan", "Folder \"%s\" (ID %lu) sits in folder %lu, which does not exist.", nm,
                    (unsigned long)d->id, (unsigned long)d->par);
        else
            p->kid_dirs++;
        if (d->par == 2)
            ndirs_root++;
    }
    if (!find_dir(c, 2))
        PROBLEM(c, "root-folder", "The catalog has no root folder record.");
    for (i = 0; i < c->ndirs; i++) {
        dir_t *d = &c->dirs[i];
        char nm[40];
        safe_name(d->name, d->nlen, nm);
        if ((uint32_t)d->valence != d->kid_files + d->kid_dirs)
            PROBLEM(c, "valence", "Folder \"%s\" (ID %lu) says it holds %u items, but the catalog has %lu.", nm,
                    (unsigned long)d->id, (unsigned)d->valence, (unsigned long)(d->kid_files + d->kid_dirs));
    }
    /* threads */
    for (i = 0; i < c->nthr; i++) {
        thr_t *t = &c->thr[i];
        if (t->type == 3) {
            dir_t *d = find_dir(c, t->key_par);
            if (!d)
                PROBLEM(c, "thread", "A folder thread record names folder %lu, which does not exist.",
                        (unsigned long)t->key_par);
            else {
                d->has_thread++;
                if (d->has_thread == 1 && (t->par != d->par || t->nlen != d->nlen || memcmp(t->name, d->name, d->nlen) != 0)) {
                    char nm[40];
                    safe_name(d->name, d->nlen, nm);
                    PROBLEM(c, "thread", "The thread record of folder \"%s\" (ID %lu) does not match the folder's parent or name.",
                            nm, (unsigned long)d->id);
                }
            }
        } else {
            file_t key, *f;
            key.id = t->key_par;
            {
                file_t *tmp = NULL;
                size_t k;
                for (k = 0; k < c->nfiles; k++) /* file threads are rare; linear */
                    if (c->files[k].id == t->key_par) {
                        tmp = &c->files[k];
                        break;
                    }
                f = tmp;
            }
            (void)key;
            if (!f)
                PROBLEM(c, "thread", "A file thread record names file %lu, which does not exist.", (unsigned long)t->key_par);
            else if (t->par != f->par || t->nlen != f->nlen || memcmp(t->name, f->name, f->nlen) != 0)
                PROBLEM(c, "thread", "The thread record of file ID %lu does not match the file's parent or name.",
                        (unsigned long)f->id);
        }
    }
    for (i = 0; i < c->ndirs; i++) {
        char nm[40];
        safe_name(c->dirs[i].name, c->dirs[i].nlen, nm);
        if (c->dirs[i].has_thread == 0)
            PROBLEM(c, "thread", "Folder \"%s\" (ID %lu) has no thread record.", nm, (unsigned long)c->dirs[i].id);
        else if (c->dirs[i].has_thread > 1)
            PROBLEM(c, "thread", "Folder \"%s\" (ID %lu) has more than one thread record.", nm, (unsigned long)c->dirs[i].id);
    }
    /* MDB counts */
    {
        uint32_t mfil = ch_rd32(c->mdb + 84), mdir = ch_rd32(c->mdb + 88);
        unsigned mroot = ch_rd16(c->mdb + 12), mrdirs = ch_rd16(c->mdb + 82);
        if (mfil != c->nfiles)
            PROBLEM(c, "mdb-count", "The volume header says %lu files, but the catalog has %lu.", (unsigned long)mfil,
                    (unsigned long)c->nfiles);
        if (c->ndirs && mdir != c->ndirs - 1)
            PROBLEM(c, "mdb-count", "The volume header says %lu folders, but the catalog has %lu (not counting the root).",
                    (unsigned long)mdir, (unsigned long)(c->ndirs - 1));
        if (mroot != nfiles_root)
            PROBLEM(c, "mdb-count", "The volume header says %u files in the root folder, but the catalog has %lu.", mroot,
                    (unsigned long)nfiles_root);
        if (mrdirs != ndirs_root)
            PROBLEM(c, "mdb-count", "The volume header says %u folders in the root folder, but the catalog has %lu.",
                    mrdirs, (unsigned long)ndirs_root);
    }
}

static void check_file_forks(ck_t *c)
{
    size_t i;
    int rs;
    for (i = 0; i < c->nfiles; i++) {
        file_t *f = &c->files[i];
        char nm[40];
        safe_name(f->name, f->nlen, nm);
        for (rs = 0; rs < 2; rs++) {
            fork_t fk;
            uint64_t have;
            fork_collect(c, f->id, rs, f->x[rs], &fk, f->id);
            claim_fork(c, f->id, rs, &fk);
            have = (uint64_t)fork_blocks(&fk) * c->alsz;
            if (f->lg[rs] > f->py[rs])
                PROBLEM(c, "fork-length", "The %s fork of \"%s\" has length %lu, more than its allocated size %lu.",
                        rs ? "resource" : "data", nm, (unsigned long)f->lg[rs], (unsigned long)f->py[rs]);
            if (f->py[rs] % c->alsz)
                PROBLEM(c, "fork-length", "The allocated size of the %s fork of \"%s\" is not a whole number of blocks.",
                        rs ? "resource" : "data", nm);
            else if (have != f->py[rs])
                PROBLEM(c, "fork-length", "The %s fork of \"%s\" is allocated %lu bytes but its extents cover %lu.",
                        rs ? "resource" : "data", nm, (unsigned long)f->py[rs], (unsigned long)have);
            free(fk.e);
        }
    }
}

static void check_bitmap(ck_t *c)
{
    size_t nbytes = ((size_t)c->nmal + 7) / 8, b;
    uint8_t *bm;
    uint32_t used = 0, leaked = 0, unmarked = 0, first_leak = 0, first_un = 0, freebks = ch_rd16(c->mdb + 34);
    if ((uint64_t)c->vbmst * 512 + nbytes > (uint64_t)c->albst * 512) {
        PROBLEM(c, "bitmap-range", "The volume bitmap does not fit between its start and the first allocation block.");
        return;
    }
    bm = (uint8_t *)ch_xmalloc(nbytes);
    if (rd_ok(c, c->base + (uint64_t)c->vbmst * 512, bm, nbytes) != 0) {
        PROBLEM(c, "bitmap-range", "The volume bitmap cannot be read.");
        free(bm);
        return;
    }
    for (b = 0; b < c->nmal; b++) {
        int bit = (bm[b >> 3] >> (7 - (b & 7))) & 1;
        if (bit)
            used++;
        if (bit && !c->owner[b]) {
            if (!leaked)
                first_leak = (uint32_t)b;
            leaked++;
        } else if (!bit && c->owner[b]) {
            if (!unmarked)
                first_un = (uint32_t)b;
            unmarked++;
        }
    }
    if (unmarked)
        PROBLEM(c, "bitmap-free", "%lu allocation blocks belong to files but are marked free in the bitmap (first is block %lu).",
                (unsigned long)unmarked, (unsigned long)first_un);
    if (leaked)
        PROBLEM(c, "bitmap-used", "%lu allocation blocks are marked used in the bitmap but belong to no file (first is block %lu).",
                (unsigned long)leaked, (unsigned long)first_leak);
    if (c->nmal - used != freebks)
        PROBLEM(c, "bitmap-count", "The volume header says %lu free blocks, but the bitmap shows %lu.", (unsigned long)freebks,
                (unsigned long)(c->nmal - used));
    free(bm);
}

static void check_volume(ck_t *c)
{
    uint8_t *mdb = c->mdb;
    fork_t xt, ct;
    ch_buf xtb, ctb;
    uint16_t xtx[6], ctx[6];
    uint32_t xtsz, ctsz, k;
    size_t got, i;
    if (rd_ok(c, c->base + 1024, mdb, sizeof c->mdb) != 0) {
        PROBLEM(c, "mdb-read", "The volume header (MDB) lies outside the image.");
        return;
    }
    if (mdb[0] != 'B' || mdb[1] != 'D') {
        PROBLEM(c, "mdb-signature", "The volume header has no HFS signature (found %02X %02X, expected 'BD').", mdb[0], mdb[1]);
        return;
    }
    c->alsz = ch_rd32(mdb + 20);
    c->nmal = ch_rd16(mdb + 18);
    c->albst = ch_rd16(mdb + 28);
    c->vbmst = ch_rd16(mdb + 14);
    if (c->alsz == 0 || c->alsz % 512) {
        PROBLEM(c, "mdb-blocksize", "The allocation block size (%lu) is not a multiple of 512.", (unsigned long)c->alsz);
        return;
    }
    if (c->nmal == 0) {
        PROBLEM(c, "mdb-blocks", "The volume header says the volume has no allocation blocks.");
        return;
    }
    if ((uint64_t)c->albst * 512 + (uint64_t)c->nmal * c->alsz > c->part_bytes) {
        PROBLEM(c, "mdb-blocks", "The volume header describes %lu blocks of %lu bytes from sector %lu, more than the partition holds (%lu bytes).",
                (unsigned long)c->nmal, (unsigned long)c->alsz, (unsigned long)c->albst, (unsigned long)c->part_bytes);
        return;
    }
    if (ch_rd16(mdb + 34) > c->nmal)
        PROBLEM(c, "mdb-blocks", "The free block count (%u) is more than the number of blocks (%lu).",
                (unsigned)ch_rd16(mdb + 34), (unsigned long)c->nmal);
    c->r->n_alloc_blocks = c->nmal;
    c->owner = (uint32_t *)ch_xmalloc_array(c->nmal, sizeof *c->owner);
    memset(c->owner, 0, (size_t)c->nmal * sizeof *c->owner);
    xtsz = ch_rd32(mdb + 130);
    ctsz = ch_rd32(mdb + 146);
    for (k = 0; k < 6; k++) {
        xtx[k] = ch_rd16(mdb + 134 + 2 * k);
        ctx[k] = ch_rd16(mdb + 150 + 2 * k);
    }
    /* extents file (no overflow) */
    fork_collect(c, 3, 0, xtx, &xt, 3);
    claim_fork(c, 3, 0, &xt);
    if ((uint64_t)fork_blocks(&xt) * c->alsz != xtsz)
        PROBLEM(c, "mdb-btree", "The extents file's size (%lu) does not match its extents (%lu blocks).", (unsigned long)xtsz,
                (unsigned long)fork_blocks(&xt));
    got = fork_read(c, &xt, xtsz, &xtb);
    if (got < xtsz || xtsz < NODE) {
        PROBLEM(c, "mdb-btree", "The extents file cannot be read.");
    } else {
            walk_tree(c, "Extents", 0, xtb.p, xtb.len);
        qsort(c->ovf, c->novf, sizeof *c->ovf, ovf_cmp);
    }
    ch_buf_free(&xtb);
    /* catalog file (may continue in the extents file) */
    fork_collect(c, 4, 0, ctx, &ct, 4);
    claim_fork(c, 4, 0, &ct);
    if ((uint64_t)fork_blocks(&ct) * c->alsz != ctsz)
        PROBLEM(c, "mdb-btree", "The catalog file's size (%lu) does not match its extents (%lu blocks).", (unsigned long)ctsz,
                (unsigned long)fork_blocks(&ct));
    got = fork_read(c, &ct, ctsz, &ctb);
    if (got < ctsz || ctsz < NODE) {
        PROBLEM(c, "mdb-btree", "The catalog file cannot be read.");
    } else {
        walk_tree(c, "Catalog", 1, ctb.p, ctb.len);
        check_catalog_content(c);
        check_file_forks(c);
    }
    ch_buf_free(&ctb);
    free(xt.e);
    free(ct.e);
    /* bad-block file (CNID 5) lives only in the overflow file */
    {
        uint16_t none[6] = {0, 0, 0, 0, 0, 0};
        fork_t bb;
        fork_collect(c, 5, 0, none, &bb, 5);
        claim_fork(c, 5, 0, &bb);
        free(bb.e);
    }
    for (i = 0; i < c->novf; i++)
        if (!c->ovf[i].used) {
            PROBLEM(c, "overflow-orphan", "An extents-overflow record for CNID %lu (%s fork, from block %u) belongs to no file or does not continue its fork.",
                    (unsigned long)c->ovf[i].fid, c->ovf[i].fork == 0xFF ? "resource" : "data", (unsigned)c->ovf[i].fabn);
            if (c->r->n_problems >= CH_HFS_CHECK_MAX)
                break;
        }
    check_bitmap(c);
}

/* ------------------------------------------------------------------ entry points */

static int locate(ck_t *c)
{
    uint8_t s[512];
    unsigned idx;
    if (c->size < 4096) {
        snprintf(c->r->error, sizeof c->r->error, "the image is too small to be a disk (%lu bytes)", (unsigned long)c->size);
        return -1;
    }
    for (idx = 1; idx < 64 && (uint64_t)(idx + 1) * 512 <= c->size; idx++) {
        char type[33];
        if (c->rd(c->ctx, (uint64_t)idx * 512, s, 512) != 0) {
            snprintf(c->r->error, sizeof c->r->error, "cannot read partition map entry %u", idx);
            return -1;
        }
        if (s[0] != 'P' || s[1] != 'M')
            continue;
        memcpy(type, s + 48, 32);
        type[32] = 0;
        if (strcmp(type, "Apple_HFS") == 0) {
            uint64_t st = ch_rd32(s + 8), len = ch_rd32(s + 12);
            if (st + len > c->size / 512) {
                PROBLEM(c, "apm-range", "The partition map says the HFS partition ends at sector %lu, beyond the end of the image.",
                        (unsigned long)(st + len));
                len = c->size / 512 > st ? c->size / 512 - st : 0;
            }
            c->base = st * 512;
            c->part_bytes = len * 512;
            c->r->part_start_sector = st;
            c->r->part_sectors = len;
            return 0;
        }
    }
    /* a bare partition (dd of the HFS volume) */
    if (c->rd(c->ctx, 1024, s, 2) == 0 && s[0] == 'B' && s[1] == 'D') {
        c->base = 0;
        c->part_bytes = c->size;
        c->r->part_sectors = c->size / 512;
        return 0;
    }
    PROBLEM(c, "apm-no-hfs", "The partition map has no Apple_HFS partition.");
    return 1;
}

int ch_hfs_check_reader(ch_hfs_read_fn rd, void *ctx, uint64_t size, ch_hfs_check *r)
{
    ck_t c;
    int lc;
    memset(r, 0, sizeof *r);
    memset(&c, 0, sizeof c);
    c.r = r;
    c.rd = rd;
    c.ctx = ctx;
    c.size = size;
    lc = locate(&c);
    if (lc < 0)
        return -1;
    if (lc == 0) {
        check_volume(&c);
        if (r->n_start_block_recs) {
            snprintf(r->notes[0].text, sizeof r->notes[0].text,
                     "%lu file records have a nonzero start-block field (filStBlk/filRStBlk); harmless to Copland, "
                     "fsck.hfs reports it.",
                     (unsigned long)r->n_start_block_recs);
            r->notes[0].code = "start-blocks";
            r->n_notes = 1;
        }
    }
    free(c.owner);
    free(c.dirs);
    free(c.files);
    free(c.thr);
    free(c.ovf);
    return 0;
}

typedef struct {
    const uint8_t *p;
    size_t len;
} memctx;

static int mem_rd(void *ctx, uint64_t off, void *dst, size_t n)
{
    const memctx *m = (const memctx *)ctx;
    if (off > m->len || m->len - off < n)
        return -1;
    memcpy(dst, m->p + off, n);
    return 0;
}

int ch_hfs_check_mem(const uint8_t *img, size_t len, ch_hfs_check *r)
{
    memctx m;
    m.p = img;
    m.len = len;
    return ch_hfs_check_reader(mem_rd, &m, len, r);
}

static int seek64(FILE *f, uint64_t off)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

static int file_rd(void *ctx, uint64_t off, void *dst, size_t n)
{
    FILE *f = (FILE *)ctx;
    if (seek64(f, off) != 0 || fread(dst, 1, n, f) != n)
        return -1;
    return 0;
}

int ch_hfs_check_image(const char *path, ch_hfs_check *r)
{
    FILE *f = fopen(path, "rb");
    long long sz;
    int rc;
    if (!f) {
        memset(r, 0, sizeof *r);
        snprintf(r->error, sizeof r->error, "cannot open %s", path);
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        memset(r, 0, sizeof *r);
        snprintf(r->error, sizeof r->error, "cannot size %s", path);
        return -1;
    }
#ifdef _WIN32
    sz = _ftelli64(f);
#else
    sz = (long long)ftello(f);
#endif
    if (sz < 0) {
        fclose(f);
        memset(r, 0, sizeof *r);
        snprintf(r->error, sizeof r->error, "cannot size %s", path);
        return -1;
    }
    rc = ch_hfs_check_reader(file_rd, f, (uint64_t)sz, r);
    fclose(f);
    return rc;
}
