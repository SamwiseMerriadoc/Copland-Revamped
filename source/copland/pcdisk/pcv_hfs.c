/*
 * pcv_hfs.c: the synthesized classic HFS volume. Nothing of it is stored: every sector is computed from the
 * folder and file arrays when it is read.
 *
 *   sector 0,1     boot blocks, zero
 *   sector 2       Master Directory Block
 *   sector 3..     volume bitmap
 *   al_start..     allocation blocks: the extents tree (the bad-block file's one record), the catalog tree, then every file's data fork
 *                  and resource fork, each in one piece
 *   last but one   alternate Master Directory Block
 *
 * Catalog leaf records are numbered in key order: record 0 is the root folder under parent 1; then for each
 * folder, in catalog ID order (the order of the folder array), its thread record and its children. Only the
 * number of the first record of each leaf is kept.
 */
#include "pcv_internal.h"

enum {
    NODE = 512,
    LEAF_ROOM = NODE - 14 - 2, /* for records and their offsets */
    INDEX_FAN = 11,            /* index records of 42 bytes that fit a node */
    MAP_HEADER_BITS = 2048,
    MAP_NODE_BITS = 492 * 8,  /* as real HFS: the node less 20 bytes */
    RECORD_MAX = 140,
    MIN_SECTORS = 1600,
    /* D11E4's Finder takes a volume of less than 2 MB for a floppy (TDisk::IsFloppy: allocation blocks times
     * their size). The volume made from a source of 2 MB or more is therefore at least 4 MB, so that a hard
     * disk partition with little on it has the hard disk icon; the margin covers blocks the Finder takes off. */
    ICON_SOURCE_SECTORS = 4096,
    ICON_MIN_SECTORS = 4200,
    BAD_FILE_ID = 5, /* HFS's file of bad blocks: extents records only, no catalog entry */
    MAX_BLOCKS = 65535,
    /* fsck_hfs refuses a volume with more than MAX_BLOCKS blocks' worth of sectors in all, so the blocks leave
     * room for the boot blocks, the MDBs, the bitmap and the free last block */
    MOST_USED = MAX_BLOCKS - 32
};

static uint32_t div_up(uint32_t a, uint32_t b)
{
    return a / b + (a % b != 0u ? 1u : 0u);
}

static uint32_t sectors_of(uint32_t bytes)
{
    return div_up(bytes, PCV_SECTOR);
}

static const pcv_extra *extra_of(const pcv_volume *v, const pcv_node *n)
{
    if ((n->flags & PCV_F_DIR) != 0u || n->extra == 0u)
        return NULL;
    return (const pcv_extra *)pcv_vec_at(&v->extras, n->extra - 1u);
}

/* ---- catalog records -------------------------------------------------------------------------------- */

/* The key (parent, name) at the start of rec; returns the offset of the record's data. */
static uint32_t put_key(uint8_t *rec, uint32_t parent, const uint8_t *name, uint32_t len)
{
    rec[0] = (uint8_t)(6u + len);
    pcv_put32(rec + 2, parent);
    rec[6] = (uint8_t)len;
    pcv_copy(rec + 7, name, len);
    return (7u + len + 1u) & ~1u;
}

static void put_finder(const pcv_volume *v, uint8_t *info, const pcv_node *n, const uint8_t *name, uint32_t len)
{
    const pcv_extra *x = extra_of(v, n);
    uint32_t flags;

    if (x != NULL && x->has_finder) {
        pcv_copy(info, x->finder, 16);
    } else if ((n->flags & PCV_F_DIR) == 0u) {
        pcv_type_creator(name, len, info, info + 4);
    }
    flags = ((uint32_t)info[8] << 8) | info[9];
    if ((n->flags & PCV_F_HIDDEN) != 0u)
        flags |= 0x4000u; /* invisible */
    pcv_put16(info + 8, flags);
}

static uint32_t folder_record(uint8_t *d, uint32_t id, uint32_t valence, uint32_t mdate, uint32_t cdate)
{
    d[0] = 1;
    pcv_put16(d + 4, valence);
    pcv_put32(d + 6, id);
    pcv_put32(d + 10, cdate);
    pcv_put32(d + 14, mdate);
    return 70;
}

/* Catalog leaf record number seq (< v->records) into rec, which is RECORD_MAX bytes; returns its length. */
static uint32_t make_record(const pcv_volume *v, uint32_t seq, uint8_t *rec)
{
    uint32_t lo, hi, d, thread, off, len = 0, i;
    const pcv_dir *dir;
    const uint8_t *name = NULL;
    uint8_t *p;

    pcv_zero(rec, RECORD_MAX);
    if (seq == 0u) { /* the root folder, under parent 1 */
        off = put_key(rec, 1, v->name, v->name_len);
        dir = pcv_dir_at(v, 0);
        if (v->icon != NULL)
            pcv_put16(rec + off + 30, 0x0400u); /* frFlags: the folder has a custom icon */
        return off + folder_record(rec + off, 2, dir->count, v->root_mdate, v->root_cdate);
    }
    lo = 0;
    hi = v->dirs.n;
    while (hi - lo > 1u) { /* the last folder whose thread is not after seq */
        uint32_t mid = lo + (hi - lo) / 2u;
        if (pcv_dir_at(v, mid)->seq <= seq)
            lo = mid;
        else
            hi = mid;
    }
    d = lo;
    dir = pcv_dir_at(v, d);
    thread = dir->seq;
    if (seq == thread) {
        off = put_key(rec, dir->id, NULL, 0);
        p = rec + off;
        p[0] = 3;
        pcv_put32(p + 10, dir->parent);
        if (d == 0u) {
            name = v->name;
            len = v->name_len;
        } else {
            name = pcv_node_name(v, pcv_node_at(v, dir->node), &len);
        }
        p[14] = (uint8_t)len;
        pcv_copy(p + 15, name, len);
        return off + 46u;
    }
    i = dir->first + (seq - thread - 1u);
    {
        const pcv_node *n = pcv_node_at(v, i);

        name = pcv_node_name(v, n, &len);
        off = put_key(rec, dir->id, name, len);
        p = rec + off;
        if ((n->flags & PCV_F_DIR) != 0u) {
            folder_record(p, n->id, pcv_dir_at(v, n->extra)->count, n->mdate, n->cdate);
            put_finder(v, p + 22, n, name, len);
            return off + 70u;
        }
        {
            const pcv_extra *x = extra_of(v, n);
            uint32_t rlen = x != NULL ? x->rsrc_len : 0u;
            uint32_t dblk = div_up(sectors_of(n->size), v->spab), rblk = div_up(sectors_of(rlen), v->spab);
            uint32_t bytes = v->spab * PCV_SECTOR;

            p[0] = 2;
            p[2] = (n->flags & PCV_F_LOCKED) != 0u ? 0x01u : 0u; /* the volume itself is locked */
            put_finder(v, p + 4, n, name, len);
            pcv_put32(p + 20, n->id);
            pcv_put32(p + 26, n->size);
            pcv_put32(p + 30, dblk * bytes);
            pcv_put32(p + 36, rlen);
            pcv_put32(p + 40, rblk * bytes);
            pcv_put32(p + 44, n->cdate);
            pcv_put32(p + 48, n->mdate);
            if (x != NULL && x->has_finder)
                pcv_copy(p + 56, x->finder + 16, 16);
            /* filStBlk (24) and filRStBlk (34) stay 0: Apple's fsck_hfs takes a value there for a damaged
             * record ("Reserved fields in the catalog record have incorrect data") */
            if (dblk != 0u) {
                pcv_put16(p + 74, n->al);
                pcv_put16(p + 76, dblk);
            }
            if (rblk != 0u) {
                pcv_put16(p + 86, n->al + dblk);
                pcv_put16(p + 88, rblk);
            }
            return off + 102u;
        }
    }
}

/* ---- B-tree nodes ----------------------------------------------------------------------------------- */

static void map_bits(uint8_t *to, uint32_t bytes, uint32_t first_bit, uint32_t used)
{
    uint32_t i;

    for (i = 0; i < bytes * 8u && first_bit + i < used; i++)
        to[i >> 3] = (uint8_t)(to[i >> 3] | (0x80u >> (i & 7u)));
}

static void header_node(uint8_t *n, uint32_t depth, uint32_t root, uint32_t records, uint32_t first,
                        uint32_t last, uint32_t max_key, uint32_t total, uint32_t used, uint32_t maps)
{
    pcv_put32(n, maps != 0u ? 1u : 0u);
    n[8] = 1;
    pcv_put16(n + 10, 3);
    pcv_put16(n + 14, depth);
    pcv_put32(n + 16, root);
    pcv_put32(n + 20, records);
    pcv_put32(n + 24, first);
    pcv_put32(n + 28, last);
    pcv_put16(n + 32, NODE);
    pcv_put16(n + 34, max_key);
    pcv_put32(n + 36, total);
    pcv_put32(n + 40, total - used);
    map_bits(n + 248, MAP_HEADER_BITS / 8, 0, used);
    pcv_put16(n + 510, 14);
    pcv_put16(n + 508, 120);
    pcv_put16(n + 506, 248);
    pcv_put16(n + 504, 504);
}

static void map_node(uint8_t *n, uint32_t index, uint32_t maps, uint32_t used)
{
    pcv_put32(n, index < maps ? index + 1u : 0u);
    n[8] = 2;
    pcv_put16(n + 10, 1);
    map_bits(n + 14, MAP_NODE_BITS / 8, MAP_HEADER_BITS + (index - 1u) * MAP_NODE_BITS, used);
    pcv_put16(n + 510, 14);
    pcv_put16(n + 508, 506);
}

/*
 * Node k of the extents file, into a zeroed sector. The blocks between the last file and the volume's last block
 * belong to the bad-block file, so that the locked volume shows (next to) nothing available; its one record is
 * the tree's one leaf, behind the header node (and the map nodes).
 */
static void extents_node(const pcv_volume *v, uint32_t k, uint8_t *n)
{
    uint32_t bad = v->n_al - 1u - v->used_al, leaf = 1u + v->xt_maps, has = bad != 0u ? 1u : 0u;

    if (k == 0u) {
        header_node(n, has, has ? leaf : 0u, has, has ? leaf : 0u, has ? leaf : 0u, 7, v->xt_nodes, leaf + has,
                    v->xt_maps);
    } else if (k <= v->xt_maps) {
        map_node(n, k, v->xt_maps, leaf + has);
    } else if (k == leaf && has) {
        n[8] = 0xFF;
        n[9] = 1;
        pcv_put16(n + 10, 1);
        n[14] = 7;                       /* key: length, data fork, file, first block of the fork */
        pcv_put32(n + 16, BAD_FILE_ID);  /* (the fork and the block, 0, are already there) */
        pcv_put16(n + 22, v->used_al);   /* first extent */
        pcv_put16(n + 24, bad);
        pcv_put16(n + NODE - 2u, 14);
        pcv_put16(n + NODE - 4u, 34);    /* 8 bytes of key, 12 of three extents */
    }
}

/* Node k of the catalog file, into a zeroed sector. */
static void catalog_node(const pcv_volume *v, uint32_t k, uint8_t *n)
{
    uint8_t rec[RECORD_MAX];
    uint32_t level, j, off = 14, count = 0;

    if (k == 0u) {
        header_node(n, v->levels + 1u, v->ct_used - 1u, v->records, v->level_start[0],
                    v->level_start[0] + v->n_leaves - 1u, 37, v->ct_nodes, v->ct_used, v->ct_maps);
        return;
    }
    if (k >= v->ct_used)
        return; /* a free node */
    if (k <= v->ct_maps) {
        map_node(n, k, v->ct_maps, v->ct_used);
        return;
    }
    for (level = 0; level < v->levels && k >= v->level_start[level] + v->level_count[level]; level++)
        ;
    j = k - v->level_start[level];
    if (j + 1u < v->level_count[level])
        pcv_put32(n, k + 1u);
    if (j > 0u)
        pcv_put32(n + 4, k - 1u);
    n[9] = (uint8_t)(level + 1u);
    if (level == 0u) {
        uint32_t seq = *(const uint32_t *)pcv_vec_at(&v->leaves, j);
        uint32_t end = j + 1u < v->n_leaves ? *(const uint32_t *)pcv_vec_at(&v->leaves, j + 1u) : v->records;

        n[8] = 0xFF;
        for (; seq < end; seq++) {
            uint32_t len = make_record(v, seq, rec);
            if (off + len > NODE - 2u * (count + 2u))
                break; /* cannot happen: the leaves were laid out with these lengths */
            pcv_copy(n + off, rec, len);
            pcv_put16(n + NODE - 2u * (count + 1u), off);
            off += len;
            count++;
        }
    } else {
        uint32_t c, span = 1, child;

        for (c = 1; c < level; c++)
            span *= INDEX_FAN;
        for (child = j * INDEX_FAN; child < (j + 1u) * INDEX_FAN && child < v->level_count[level - 1u]; child++) {
            uint32_t seq = *(const uint32_t *)pcv_vec_at(&v->leaves, child * span);

            make_record(v, seq, rec);
            n[off] = 37;
            pcv_copy(n + off + 2u, rec + 2, 5u + rec[6]);
            pcv_put32(n + off + 38u, v->level_start[level - 1u] + child);
            pcv_put16(n + NODE - 2u * (count + 1u), off);
            off += 42u;
            count++;
        }
    }
    pcv_put16(n + 10, count);
    pcv_put16(n + NODE - 2u * (count + 1u), off);
}

/* ---- layout ----------------------------------------------------------------------------------------- */

/* Which leaf records go into which leaf. */
static int pack_leaves(pcv_volume *v)
{
    uint8_t rec[RECORD_MAX];
    uint32_t seq, room = 0;

    v->records = 1u + v->dirs.n + v->nodes.n;
    for (seq = 0; seq < v->records; seq++) {
        uint32_t need = make_record(v, seq, rec) + 2u;
        if (need > room) {
            uint32_t *start = (uint32_t *)pcv_vec_push(v, &v->leaves);
            if (start == NULL)
                return PCV_E_MEMORY;
            *start = seq;
            room = LEAF_ROOM;
        }
        room -= need;
    }
    v->n_leaves = v->leaves.n;
    return PCV_OK;
}

/* The nodes of a tree file of `spab`-node allocation blocks that must hold `others` nodes besides maps. */
static uint32_t tree_blocks(uint32_t others, uint32_t min_nodes, uint32_t spab, uint32_t *nodes, uint32_t *maps)
{
    uint32_t m = 0, t, want, k;

    for (k = 0; k < 8u; k++) {
        t = others + m;
        if (t < min_nodes)
            t = min_nodes;
        t = div_up(t, spab) * spab;
        want = t > MAP_HEADER_BITS ? div_up(t - MAP_HEADER_BITS, MAP_NODE_BITS) : 0u;
        if (want <= m)
            break;
        m = want;
    }
    *nodes = div_up(others + m < min_nodes ? min_nodes : others + m, spab) * spab;
    *maps = m;
    return *nodes / spab;
}

/* Allocation blocks needed with blocks of spab sectors (stops counting beyond MAX_BLOCKS). */
static uint32_t blocks_needed(const pcv_volume *v, uint32_t spab, uint32_t tree_others)
{
    uint32_t nodes, maps, used, i;

    used = tree_blocks(1, 4, spab, &nodes, &maps);
    used += tree_blocks(tree_others, 4, spab, &nodes, &maps);
    for (i = 0; i < v->nodes.n && used <= MAX_BLOCKS; i++) {
        const pcv_node *n = pcv_node_at(v, i);
        const pcv_extra *x = extra_of(v, n);
        if ((n->flags & PCV_F_DIR) != 0u)
            continue;
        used += div_up(sectors_of(n->size), spab);
        if (x != NULL)
            used += div_up(sectors_of(x->rsrc_len), spab);
    }
    return used;
}

int pcv_hfs_layout(pcv_volume *v)
{
    uint32_t others = 1, spab = 1, low, high, i, cursor, count, forks = 0, pad_blocks;
    int r;

    v->spab = 1; /* any value: the records' lengths do not depend on it */
    r = pack_leaves(v);
    if (r != PCV_OK)
        return r;
    count = v->n_leaves;
    v->level_count[0] = count;
    others += count;
    v->levels = 0;
    while (count > 1u) {
        count = div_up(count, INDEX_FAN);
        v->level_count[++v->levels] = count;
        others += count;
    }
    v->files = 0;
    for (i = 0; i < v->nodes.n; i++) {
        const pcv_node *n = pcv_node_at(v, i);
        const pcv_extra *x = extra_of(v, n);
        if ((n->flags & PCV_F_DIR) != 0u)
            continue;
        v->files++;
        forks += (n->size != 0u ? 1u : 0u) + (x != NULL && x->rsrc_len != 0u ? 1u : 0u);
    }
    for (i = 0; i < pcv_dir_at(v, 0)->count; i++) {
        if ((pcv_node_at(v, i)->flags & PCV_F_DIR) != 0u)
            v->root_folders++;
        else
            v->root_files++;
    }
    if (forks > MAX_BLOCKS - 3u)
        return PCV_E_TOO_MANY;
    /* the smallest allocation block with which the block numbers fit 16 bits */
    while (blocks_needed(v, spab, others) > MOST_USED) {
        if (spab >= (1u << 22))
            return PCV_E_TOO_MANY;
        spab *= 2u;
    }
    low = spab / 2u; /* does not fit (or is 0) */
    high = spab;
    while (high - low > 1u) {
        uint32_t mid = low + (high - low) / 2u;
        if (blocks_needed(v, mid, others) > MOST_USED)
            low = mid;
        else
            high = mid;
    }
    v->spab = spab = high;

    v->xt_al = tree_blocks(1, 4, spab, &v->xt_nodes, &v->xt_maps);
    v->ct_al = tree_blocks(others, 4, spab, &v->ct_nodes, &v->ct_maps);
    v->ct_used = others + v->ct_maps;
    count = 1u + v->ct_maps;
    for (i = 0; i <= v->levels; i++) {
        v->level_start[i] = count;
        count += v->level_count[i];
    }
    cursor = v->xt_al + v->ct_al;
    for (i = 0; i < v->nodes.n; i++) {
        pcv_node *n = pcv_node_at(v, i);
        const pcv_extra *x = extra_of(v, n);
        n->al = (uint16_t)cursor;
        if ((n->flags & PCV_F_DIR) != 0u)
            continue;
        cursor += div_up(sectors_of(n->size), spab);
        if (x != NULL)
            cursor += div_up(sectors_of(x->rsrc_len), spab);
    }
    v->used_al = cursor;
    pad_blocks = div_up(v->units >= ICON_SOURCE_SECTORS ? ICON_MIN_SECTORS : MIN_SECTORS, spab);
    /* Apple's fsck_hfs takes a volume whose last block is in use for a damaged one: that block stays free */
    v->n_al = cursor + 1u < pad_blocks && pad_blocks <= MAX_BLOCKS ? pad_blocks : cursor + 1u;
    v->bm_secs = div_up(v->n_al, PCV_SECTOR * 8u);
    if (v->n_al > (0x7FFFFFFFu - 3u - v->bm_secs - 3u) / spab)
        return PCV_E_TOO_LARGE;
    /* Apple's fsck_hfs sizes the bitmap for as many blocks as the whole volume could hold, the sectors before
     * and behind the allocation area included; one more sector where those make the difference */
    if (v->bm_secs < div_up((3u + v->bm_secs + v->n_al * spab + 2u) / spab, PCV_SECTOR * 8u))
        v->bm_secs++;
    v->al_start = 3u + v->bm_secs;
    v->total_secs = v->al_start + v->n_al * spab + 2u;
    return PCV_OK;
}

/* ---- sectors ---------------------------------------------------------------------------------------- */

static void make_mdb(const pcv_volume *v, uint8_t *m)
{
    uint32_t block = v->spab * PCV_SECTOR, i;

    pcv_put16(m, 0x4244); /* 'BD' */
    pcv_put32(m + 2, v->root_cdate);
    pcv_put32(m + 6, v->root_mdate);
    /* locked by software and hardware, unmounted cleanly; with a bad-block file ("spared blocks"), without
     * which bit Apple's fsck_hfs does not look for that file and takes its blocks for orphans */
    pcv_put16(m + 10, v->n_al - 1u != v->used_al ? 0x8380u : 0x8180u);
    pcv_put16(m + 12, v->root_files);
    pcv_put16(m + 14, 3);
    pcv_put16(m + 18, v->n_al);
    pcv_put32(m + 20, block);
    pcv_put32(m + 24, block);
    pcv_put16(m + 28, v->al_start);
    pcv_put32(m + 30, v->max_id < PCV_FIRST_ID ? PCV_FIRST_ID : v->max_id + 1u); /* the next free ID */
    pcv_put16(m + 34, 1); /* the last block only */
    m[36] = v->name_len;
    for (i = 0; i < v->name_len; i++)
        m[37u + i] = v->name[i];
    pcv_put32(m + 74, v->xt_al * block);
    pcv_put32(m + 78, v->ct_al * block);
    pcv_put16(m + 82, v->root_folders);
    pcv_put32(m + 84, v->files);
    pcv_put32(m + 88, v->dirs.n - 1u);
    pcv_put32(m + 130, v->xt_al * block);
    pcv_put16(m + 136, v->xt_al);
    pcv_put32(m + 146, v->ct_al * block);
    pcv_put16(m + 150, v->xt_al);
    pcv_put16(m + 152, v->ct_al);
}

/*
 * Up to `want` sectors of the file data at sector `at` of the allocation area (which begins in allocation block
 * `block`). *done sectors are produced.
 */
static int file_sectors(pcv_volume *v, uint32_t at, uint32_t block, uint32_t want, uint8_t *out, uint32_t *done)
{
    uint32_t lo = 0, hi = v->nodes.n, dblk, rblk, first, run, bytes, off, have, have_secs;
    const pcv_node *n;
    const pcv_extra *x;
    pcv_stream s;
    int r;

    *done = 1;
    while (hi - lo > 1u) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (pcv_node_at(v, mid)->al <= block)
            lo = mid;
        else
            hi = mid;
    }
    n = v->nodes.n != 0u ? pcv_node_at(v, lo) : NULL;
    x = n != NULL ? extra_of(v, n) : NULL;
    if (n == NULL || (n->flags & PCV_F_DIR) != 0u || block < n->al) {
        pcv_zero(out, PCV_SECTOR);
        return PCV_OK;
    }
    dblk = div_up(sectors_of(n->size), v->spab);
    rblk = x != NULL ? div_up(sectors_of(x->rsrc_len), v->spab) : 0u;
    if (block < n->al + dblk) {
        first = n->al;
        run = dblk;
        bytes = n->size;
        s.first = n->src;
        s.size = n->size;
        s.ext = x != NULL ? x->ext : NULL;
        s.n_ext = x != NULL ? x->n_ext : 0u;
        s.ck = n->ck;
        if ((n->flags & PCV_F_BAD) != 0u)
            return PCV_E_IO;
        have = 0; /* where the fork begins in the stream */
    } else if (block < n->al + dblk + rblk && (n->flags & PCV_F_ICON) != 0u) {
        uint32_t from = (at - (n->al + dblk) * v->spab) * PCV_SECTOR;

        pcv_zero(out, PCV_SECTOR);
        if (from < PCV_ICON_FORK)
            pcv_copy(out, v->icon + from, PCV_ICON_FORK - from < PCV_SECTOR ? PCV_ICON_FORK - from : PCV_SECTOR);
        return PCV_OK;
    } else if (block < n->al + dblk + rblk) {
        first = n->al + dblk;
        run = rblk;
        bytes = x->rsrc_len;
        s = x->side;
        have = x->rsrc_off;
    } else {
        pcv_zero(out, PCV_SECTOR);
        return PCV_OK;
    }
    off = at - first * v->spab;       /* sectors into the fork */
    have_secs = run * v->spab - off;  /* sectors left in its blocks */
    if (want > have_secs)
        want = have_secs;
    if (want > 0x100000u)
        want = 0x100000u;
    pcv_zero(out, want * PCV_SECTOR);
    *done = want;
    if (off < sectors_of(bytes)) {
        uint32_t from = off * PCV_SECTOR, len = bytes - from;
        if (len > want * PCV_SECTOR)
            len = want * PCV_SECTOR;
        r = pcv_stream_read(v, &s, have + from, len, out);
        if (r != PCV_OK)
            return r;
    }
    return PCV_OK;
}

int pcv_read(pcv_volume *v, uint32_t sector, uint32_t count, void *buf)
{
    uint8_t *out = (uint8_t *)buf;

    if (v == NULL || buf == NULL || sector > v->total_secs || count > v->total_secs - sector)
        return PCV_E_PARAM;
    /* the chain steps this call may take: to the first cluster from a checkpoint, then one for each
     * cluster read, with room to spare */
    v->steps_left = (1u << v->ck_shift) + (count < 0x20000000u ? 4u * count : 0x80000000u) + 64u;
    while (count > 0u) {
        uint32_t done = 1;

        if (sector < v->al_start) {
            pcv_zero(out, PCV_SECTOR);
            if (sector == 2u)
                make_mdb(v, out);
            else if (sector >= 3u) /* every block but the last: the files', then the bad-block file's */
                map_bits(out, PCV_SECTOR, (sector - 3u) * PCV_SECTOR * 8u, v->n_al - 1u);
        } else if (sector >= v->al_start + v->n_al * v->spab) {
            pcv_zero(out, PCV_SECTOR);
            if (sector == v->total_secs - 2u)
                make_mdb(v, out);
        } else {
            uint32_t at = sector - v->al_start, block = at / v->spab;

            if (block < v->xt_al) {
                pcv_zero(out, PCV_SECTOR);
                extents_node(v, at, out);
            } else if (block < v->xt_al + v->ct_al) {
                pcv_zero(out, PCV_SECTOR);
                catalog_node(v, at - v->xt_al * v->spab, out);
            } else if (block < v->used_al) {
                int r = file_sectors(v, at, block, count, out, &done);
                if (r != PCV_OK)
                    return r;
            } else {
                pcv_zero(out, PCV_SECTOR);
            }
        }
        sector += done;
        count -= done;
        out += done * PCV_SECTOR;
    }
    return PCV_OK;
}
