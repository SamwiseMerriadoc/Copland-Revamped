/*
 * pcv_tree.c: the walk over all directories. Folders are read in the order they were met (no recursion), so
 * the children of each folder lie together in the node array, sorted by name. The catalog order is that of the
 * parent folders' IDs, which come from the disk: the folder array is sorted by ID at the end.
 */
#include "hfs_name_order.h"
#include "pcv_internal.h"

pcv_node *pcv_node_at(const pcv_volume *v, uint32_t i)
{
    return (pcv_node *)pcv_vec_at(&v->nodes, i);
}

pcv_dir *pcv_dir_at(const pcv_volume *v, uint32_t i)
{
    return (pcv_dir *)pcv_vec_at(&v->dirs, i);
}

const uint8_t *pcv_node_name(const pcv_volume *v, const pcv_node *n, uint32_t *len)
{
    *len = n->name & 0xFFu;
    return (const uint8_t *)pcv_vec_at(&v->names, n->name >> 8);
}

int pcv_stream_read(pcv_volume *v, const pcv_stream *s, uint32_t off, uint32_t len, uint8_t *out)
{
    if (off > s->size || len > s->size - off)
        return PCV_E_IO;
    return v->kind >= PCV_KIND_ISO9660 ? pcv_iso_stream(v, s, off, len, out) : pcv_fat_stream(v, s, off, len, out);
}

/* A name in the pool: it never crosses a chunk, so it can be read through one pointer. */
static int pool_name(pcv_volume *v, const uint8_t *s, uint32_t len, uint32_t *ref)
{
    uint32_t room = (1u << v->names.shift) - (v->names.n & ((1u << v->names.shift) - 1u)), i;

    if (len > room)
        while (room-- > 0u)
            if (pcv_vec_push(v, &v->names) == NULL)
                return PCV_E_MEMORY;
    *ref = (v->names.n << 8) | len;
    for (i = 0; i < len; i++) {
        uint8_t *p = (uint8_t *)pcv_vec_push(v, &v->names);
        if (p == NULL)
            return PCV_E_MEMORY;
        *p = s[i];
    }
    return PCV_OK;
}

/* Two hashes of a source name with case folded (as far as ASCII and Latin-1 go), never both 0. */
static void name_hash(const uint16_t *s, uint32_t n, uint32_t *h1, uint32_t *h2)
{
    uint32_t i, a = 2166136261u, b = 5381u;

    for (i = 0; i < n; i++) {
        uint32_t u = s[i];
        if ((u >= 'A' && u <= 'Z') || (u >= 0xC0u && u <= 0xDEu && u != 0xD7u))
            u += 32u;
        a = (a ^ u) * 16777619u;
        b = b * 33u + u + (b >> 27);
    }
    *h1 = a;
    *h2 = b | 1u;
}

/* Adds key to the set: 1: new, 0: there already, <0: no memory or more than `most` numbers. */
static int set_add(pcv_volume *v, pcv_set *s, uint32_t key, uint32_t most)
{
    uint32_t i, cap;

    key++;
    if (s->n * 2u >= s->cap) {
        uint32_t *t;
        cap = s->cap != 0u ? s->cap * 2u : 64u;
        if (s->n > most)
            return PCV_E_TOO_MANY;
        t = (uint32_t *)pcv_alloc(v, cap * 4u);
        if (t == NULL)
            return PCV_E_MEMORY;
        for (i = 0; i < s->cap; i++)
            if (s->t[i] != 0u) {
                uint32_t at = (s->t[i] * 2654435761u) & (cap - 1u);
                while (t[at] != 0u)
                    at = (at + 1u) & (cap - 1u);
                t[at] = s->t[i];
            }
        pcv_free(v, s->t, s->cap * 4u);
        s->t = t;
        s->cap = cap;
    }
    i = (key * 2654435761u) & (s->cap - 1u);
    while (s->t[i] != 0u) {
        if (s->t[i] == key)
            return 0;
        i = (i + 1u) & (s->cap - 1u);
    }
    s->t[i] = key;
    s->n++;
    return 1;
}

void pcv_set_free(pcv_volume *v, pcv_set *s)
{
    pcv_free(v, s->t, s->cap * 4u);
    s->t = NULL;
    s->cap = s->n = 0;
}

int pcv_visit(pcv_volume *v, uint32_t start)
{
    return set_add(v, &v->seen, start, v->max_items + v->dir_limit);
}

/*
 * The catalog ID of an entry (DESIGN 3.5): 16 and the first cluster (FAT) or block (ISO) of its data, so that
 * it stays while the data stays. An empty file, and a second entry that begins at the same place, get an ID
 * from 2^30 up, made from the folder and the entry's place in it. No ID reaches 2^31: the File Manager and
 * the Finder hold it in a signed long, as on a real HFS volume, which counts up from 16. (A program drop that
 * seemed to need this was a fault of the test driver, 2026-12-25.)
 */
static int give_id(pcv_volume *v, const pcv_entry *e, uint32_t *id)
{
    uint32_t most = 2u * v->max_items + 1u, h, i;
    int r;

    if (((e->flags & PCV_F_DIR) != 0u || e->size != 0u) && e->first < 0x7FFFFF00u) {
        *id = PCV_FIRST_ID + e->first;
        r = set_add(v, &v->ids, *id, most);
        if (r != 0)
            return r < 0 ? r : PCV_OK;
    }
    h = 2166136261u;
    for (i = 0; i < 32u; i += 8u)
        h = (h ^ ((v->dir_key >> i) & 0xFFu)) * 16777619u;
    for (i = 0; i < 32u; i += 8u)
        h = (h ^ ((e->pos >> i) & 0xFFu)) * 16777619u;
    for (;; h++) { /* the collision table is the set itself: the next free number */
        h = 0x40000000u | (h & 0x3FFFFFFFu);
        if (h == 0x7FFFFFFFu) /* the volume's next ID, one more, stays positive too */
            continue;
        r = set_add(v, &v->ids, h, most);
        if (r < 0)
            return r;
        if (r > 0)
            break;
    }
    *id = h;
    return PCV_OK;
}

/* What Windows leaves on a disk, and the "._" files of a Mac: invisible also without the hidden attribute.
 * The folders only in the root folder (in_root), where Windows makes them: further down one of that name may be
 * the user's, with all that is in it. */
static int left_behind(const pcv_entry *e, int in_root)
{
    if ((e->flags & PCV_F_DIR) != 0u)
        return in_root && (pcv_is_word(e->name, e->name_len, "system volume information") ||
               pcv_is_word(e->name, e->name_len, "$recycle.bin") || pcv_is_word(e->name, e->name_len, "recycler"));
    return pcv_is_word(e->name, e->name_len, "thumbs.db") || pcv_is_word(e->name, e->name_len, "desktop.ini") ||
           (e->name_len >= 2u && e->name[0] == '.' && e->name[1] == '_');
}

int pcv_add_entry(pcv_volume *v, const pcv_entry *e)
{
    uint8_t mac[PCV_MAC_NAME];
    pcv_node *n;
    pcv_hash *h;
    uint32_t len, ref = 0, i, id = 0;

    if (v->nodes.n - v->dir_first >= 0xFFFFu)
        return PCV_E_TOO_MANY;
    /* The node array may hold AppleDouble partners, which are not items: allow for them until the folder
     * is complete. */
    if (v->nodes.n >= 2u * v->max_items)
        return PCV_E_TOO_MANY;
    if ((e->flags & PCV_F_DIR) != 0u) {
        int r = pcv_visit(v, e->first);
        if (r < 0)
            return r;
        if (r == 0) { /* a folder met before: a loop or a cross-link */
            v->damaged++;
            return PCV_OK;
        }
    }
    {
        int r = give_id(v, e, &id);
        if (r != PCV_OK)
            return r;
    }
    if (id > v->max_id)
        v->max_id = id;
    len = pcv_mac_name(e->name, e->name_len, mac, PCV_MAC_NAME);
    if (pool_name(v, mac, len, &ref) != PCV_OK)
        return PCV_E_MEMORY;
    n = (pcv_node *)pcv_vec_push(v, &v->nodes);
    h = (pcv_hash *)pcv_vec_push(v, &v->hashes);
    if (n == NULL || h == NULL)
        return PCV_E_MEMORY;
    n->src = e->first;
    n->size = e->size;
    n->mdate = e->mdate;
    n->cdate = e->cdate;
    n->name = ref;
    n->flags = (uint8_t)(e->flags | (left_behind(e, v->dir_first == 0u) ? PCV_F_HIDDEN : 0));
    n->id = id;
    n->al = (uint16_t)(v->nodes.n - 1u - v->dir_first); /* the order on the disk, for equal names */
    name_hash(e->name, e->name_len, &h->h1, &h->h2);
    if ((e->flags & PCV_F_DIR) == 0u && e->name_len > 2u && e->name[0] == '.' && e->name[1] == '_')
        name_hash(e->name + 2, e->name_len - 2u, &h->s1, &h->s2);
    if (e->n_ext > 1u) {
        pcv_extra *x = (pcv_extra *)pcv_vec_push(v, &v->extras);
        if (x == NULL)
            return PCV_E_MEMORY;
        x->ext = (pcv_ext *)pcv_alloc(v, e->n_ext * (uint32_t)sizeof *x->ext);
        if (x->ext == NULL)
            return PCV_E_MEMORY;
        x->n_ext = e->n_ext;
        for (i = 0; i < e->n_ext; i++) {
            x->ext[i].lba = e->ext[i].lba;
            x->ext[i].len = e->ext[i].len;
        }
        n->extra = v->extras.n;
    }
    return PCV_OK;
}

/*
 * The volume's own icon: an invisible file "Icon\r" in the root folder; the root folder's record then carries the
 * custom icon flag. A name of the disk cannot be the same, a CR of it becomes '_'. It is not one of the disk's
 * items: no limit counts it.
 */
static int add_icon(pcv_volume *v)
{
    static const uint8_t name[5] = { 'I', 'c', 'o', 'n', '\r' };
    pcv_entry e;
    pcv_node *n;
    pcv_extra *x;
    uint32_t ref = 0, id = 0;
    int r;

    pcv_zero(&e, (uint32_t)sizeof e);
    e.pos = 0xFFFFFFFFu;
    if (v->nodes.n - v->dir_first >= 0xFFFFu)
        return PCV_OK; /* a full root folder: no icon */
    r = give_id(v, &e, &id);
    if (r != PCV_OK)
        return r;
    if (id > v->max_id)
        v->max_id = id;
    v->icon = (uint8_t *)pcv_alloc(v, PCV_ICON_FORK);
    if (v->icon == NULL || pool_name(v, name, 5, &ref) != PCV_OK)
        return PCV_E_MEMORY;
    pcv_icon_fork(v->kind >= PCV_KIND_ISO9660, v->icon);
    n = (pcv_node *)pcv_vec_push(v, &v->nodes);
    x = (pcv_extra *)pcv_vec_push(v, &v->extras);
    if (n == NULL || x == NULL)
        return PCV_E_MEMORY;
    n->mdate = v->root_mdate;
    n->cdate = v->root_cdate;
    n->name = ref;
    n->id = id;
    n->flags = PCV_F_HIDDEN | PCV_F_ICON;
    n->extra = v->extras.n;
    x->rsrc_len = PCV_ICON_FORK;
    x->has_finder = 1;
    pcv_copy(x->finder, "iconMACS", 8);
    return PCV_OK;
}

/* ---- AppleDouble ------------------------------------------------------------------------------------ */

static void node_stream(const pcv_volume *v, const pcv_node *n, pcv_stream *s)
{
    s->first = n->src;
    s->size = n->size;
    s->ext = NULL;
    s->n_ext = 0;
    s->ck = n->ck;
    if (n->extra != 0u) {
        const pcv_extra *x = (const pcv_extra *)pcv_vec_at(&v->extras, n->extra - 1u);
        s->ext = x->ext;
        s->n_ext = x->n_ext;
    }
}

/*
 * If side is a sound AppleDouble file, its resource fork and Finder information go to the file `main`.
 * 1: taken (the "._" file is not shown), 0: not a sound one (shown as a plain file), <0: error.
 */
static int take_sidecar(pcv_volume *v, pcv_node *main, pcv_node *side)
{
    uint8_t h[26 + 12 * 8], finder[32];
    pcv_stream s;
    pcv_extra *x;
    uint32_t n, i, rsrc_off = 0, rsrc_len = 0, has_finder = 0;

    node_stream(v, side, &s);
    if (v->probe_left < 4u) /* the limit of "._" reading is used up: a plain file */
        return 0;
    v->probe_left -= 4u; /* a header, its entries and the Finder information: at most 4 reads */
    if (s.size < 26u || pcv_stream_read(v, &s, 0, 26, h) != PCV_OK)
        return 0;
    n = ((uint32_t)h[24] << 8) | h[25];
    if (pcv_be32(h) != 0x00051607u || pcv_be32(h + 4) != 0x00020000u || n == 0u || n > 8u ||
        26u + 12u * n > s.size || pcv_stream_read(v, &s, 26, 12u * n, h + 26) != PCV_OK)
        return 0;
    for (i = 0; i < n; i++) {
        uint32_t id = pcv_be32(h + 26 + 12u * i), off = pcv_be32(h + 30 + 12u * i);
        uint32_t len = pcv_be32(h + 34 + 12u * i);

        if (off > s.size || len > s.size - off)
            return 0;
        if (id == 2u) {
            rsrc_off = off;
            rsrc_len = len;
        } else if (id == 9u && len >= 32u && !has_finder) {
            /* real files have it just after the header; only the first one is read */
            if (off > 65536u || pcv_stream_read(v, &s, off, 32, finder) != PCV_OK)
                return 0;
            has_finder = 1;
        }
    }
    if (v->kind < PCV_KIND_ISO9660) {
        int cut, r = pcv_fat_check(v, s.first, s.size, &v->side_walk_left, &s.ck, &cut);
        if (r < 0)
            return r;
        if (r == 0 || cut)
            return 0;
    }
    if (main->extra == 0u) {
        if (pcv_vec_push(v, &v->extras) == NULL)
            return PCV_E_MEMORY;
        main->extra = v->extras.n;
    }
    x = (pcv_extra *)pcv_vec_at(&v->extras, main->extra - 1u);
    x->side.first = s.first;
    x->side.size = s.size;
    x->side.ext = s.ext; /* the list stays with the sidecar's own record, which is never freed before unmount */
    x->side.n_ext = s.n_ext;
    x->side.ck = s.ck;
    x->rsrc_off = rsrc_off;
    x->rsrc_len = rsrc_len;
    x->has_finder = (uint8_t)has_finder;
    if (has_finder)
        pcv_copy(x->finder, finder, 32);
    return 1;
}

static int hash_less(const pcv_volume *v, const uint32_t *order, uint32_t a, uint32_t b)
{
    const pcv_hash *x = (const pcv_hash *)pcv_vec_at(&v->hashes, order[a]);
    const pcv_hash *y = (const pcv_hash *)pcv_vec_at(&v->hashes, order[b]);

    return x->h1 != y->h1 ? x->h1 < y->h1 : x->h2 < y->h2;
}

static void hash_sift(const pcv_volume *v, uint32_t *order, uint32_t at, uint32_t n)
{
    for (;;) {
        uint32_t c = at * 2u + 1u, t;
        if (c >= n)
            return;
        if (c + 1u < n && hash_less(v, order, c, c + 1u))
            c++;
        if (!hash_less(v, order, at, c))
            return;
        t = order[at];
        order[at] = order[c];
        order[c] = t;
        at = c;
    }
}

/* Joins the "._" files of the folder just read to their partners and takes them out of the node array. */
static int pair_sidecars(pcv_volume *v)
{
    uint32_t first = v->dir_first, n = v->nodes.n - first, i, any = 0, *order, w;
    int result = PCV_OK;

    for (i = 0; i < n; i++)
        any |= ((const pcv_hash *)pcv_vec_at(&v->hashes, i))->s2;
    if (any == 0u)
        return PCV_OK;
    order = (uint32_t *)pcv_alloc(v, n * 4u);
    if (order == NULL)
        return PCV_E_MEMORY;
    for (i = 0; i < n; i++)
        order[i] = i;
    for (i = n / 2u; i-- > 0u;)
        hash_sift(v, order, i, n);
    for (i = n; i-- > 1u;) {
        uint32_t t = order[0];
        order[0] = order[i];
        order[i] = t;
        hash_sift(v, order, 0, i);
    }
    for (i = 0; i < n && result == PCV_OK; i++) {
        const pcv_hash *h = (const pcv_hash *)pcv_vec_at(&v->hashes, i);
        uint32_t lo = 0, hi = n;
        pcv_node *side = pcv_node_at(v, first + i), *main;
        int r;

        if (h->s2 == 0u)
            continue;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            const pcv_hash *m = (const pcv_hash *)pcv_vec_at(&v->hashes, order[mid]);
            if (m->h1 < h->s1 || (m->h1 == h->s1 && m->h2 < h->s2))
                lo = mid + 1u;
            else
                hi = mid;
        }
        if (lo >= n || order[lo] == i)
            continue;
        {
            const pcv_hash *m = (const pcv_hash *)pcv_vec_at(&v->hashes, order[lo]);
            if (m->h1 != h->s1 || m->h2 != h->s2 || m->s2 != 0u)
                continue;
        }
        main = pcv_node_at(v, first + order[lo]);
        if ((main->flags & PCV_F_DIR) != 0u)
            continue;
        r = take_sidecar(v, main, side);
        if (r < 0)
            result = r;
        else if (r > 0)
            side->flags |= PCV_F_DROP;
    }
    pcv_free(v, order, n * 4u);
    for (w = first, i = first; i < v->nodes.n; i++) {
        const pcv_node *from = pcv_node_at(v, i);
        if ((from->flags & PCV_F_DROP) == 0u) {
            if (w != i)
                pcv_copy(pcv_node_at(v, w), from, (uint32_t)sizeof *from);
            w++;
        }
    }
    v->nodes.n = w;
    return result;
}

/* ---- order and unique names ------------------------------------------------------------------------- */

static int node_compare(const pcv_volume *v, uint32_t a, uint32_t b)
{
    uint32_t la, lb;
    const uint8_t *x = pcv_node_name(v, pcv_node_at(v, a), &la);
    const uint8_t *y = pcv_node_name(v, pcv_node_at(v, b), &lb);

    return hfs_name_compare(x, la, y, lb);
}

static int node_less(const pcv_volume *v, uint32_t a, uint32_t b)
{
    int c = node_compare(v, a, b);

    return c != 0 ? c < 0 : pcv_node_at(v, a)->al < pcv_node_at(v, b)->al;
}

static void node_swap(const pcv_volume *v, uint32_t a, uint32_t b)
{
    pcv_node t;

    pcv_copy(&t, pcv_node_at(v, a), (uint32_t)sizeof t);
    pcv_copy(pcv_node_at(v, a), pcv_node_at(v, b), (uint32_t)sizeof t);
    pcv_copy(pcv_node_at(v, b), &t, (uint32_t)sizeof t);
}

static void node_sift(const pcv_volume *v, uint32_t base, uint32_t at, uint32_t n)
{
    for (;;) {
        uint32_t c = at * 2u + 1u;
        if (c >= n)
            return;
        if (c + 1u < n && node_less(v, base + c, base + c + 1u))
            c++;
        if (!node_less(v, base + at, base + c))
            return;
        node_swap(v, base + at, base + c);
        at = c;
    }
}

/* Heap sort: in place, no recursion. */
static void sort_nodes(const pcv_volume *v, uint32_t base, uint32_t n)
{
    uint32_t i;

    for (i = n / 2u; i-- > 0u;)
        node_sift(v, base, i, n);
    for (i = n; i-- > 1u;) {
        node_swap(v, base, base + i);
        node_sift(v, base, 0, i);
    }
}

/* Sorts a folder's children and renames all but the first of names the Mac would take for the same. */
static int sort_and_name(pcv_volume *v, uint32_t first, uint32_t n)
{
    uint32_t round, i;

    for (round = 0; round < 16u; round++) {
        uint32_t renamed = 0;

        sort_nodes(v, first, n);
        /* from the end, so that a rename does not disturb the comparisons still to be made */
        for (i = n; i-- > 1u;) {
            pcv_node *node = pcv_node_at(v, first + i);
            uint8_t name[PCV_MAC_NAME], old[PCV_MAC_NAME];
            uint32_t len, ref = 0, k;
            const uint8_t *s;
            static const char *const mark[16] = { "#",  "#1-", "#2-", "#3-", "#4-", "#5-", "#6-", "#7-",
                                                  "#8-", "#9-", "#A-", "#B-", "#C-", "#D-", "#E-", "#F-" };

            if (node_compare(v, first + i - 1u, first + i) != 0)
                continue;
            s = pcv_node_name(v, node, &len);
            for (k = 0; k < len; k++)
                old[k] = s[k];
            len = pcv_suffix_name(old, len, mark[round], node->al, name, PCV_MAC_NAME);
            if (pool_name(v, name, len, &ref) != PCV_OK)
                return PCV_E_MEMORY;
            node->name = ref;
            renamed++;
        }
        if (renamed == 0u)
            return PCV_OK;
    }
    return PCV_E_DAMAGED; /* a disk built to defeat every suffix */
}

/* The folders into the order of their catalog IDs (heap sort), and the thread record numbers. */
static void dir_sift(const pcv_volume *v, uint32_t at, uint32_t n)
{
    for (;;) {
        uint32_t c = at * 2u + 1u;
        pcv_dir t;

        if (c >= n)
            return;
        if (c + 1u < n && pcv_dir_at(v, c)->id < pcv_dir_at(v, c + 1u)->id)
            c++;
        if (pcv_dir_at(v, at)->id >= pcv_dir_at(v, c)->id)
            return;
        pcv_copy(&t, pcv_dir_at(v, at), (uint32_t)sizeof t);
        pcv_copy(pcv_dir_at(v, at), pcv_dir_at(v, c), (uint32_t)sizeof t);
        pcv_copy(pcv_dir_at(v, c), &t, (uint32_t)sizeof t);
        at = c;
    }
}

static void order_dirs(const pcv_volume *v)
{
    uint32_t n = v->dirs.n, i, seq = 1;

    for (i = n / 2u; i-- > 0u;)
        dir_sift(v, i, n);
    for (i = n; i-- > 1u;) {
        pcv_dir t;
        pcv_copy(&t, pcv_dir_at(v, 0), (uint32_t)sizeof t);
        pcv_copy(pcv_dir_at(v, 0), pcv_dir_at(v, i), (uint32_t)sizeof t);
        pcv_copy(pcv_dir_at(v, i), &t, (uint32_t)sizeof t);
        dir_sift(v, 0, i);
    }
    for (i = 0; i < n; i++) {
        pcv_dir *d = pcv_dir_at(v, i);
        if (d->node != PCV_NO_DIR)
            pcv_node_at(v, d->node)->extra = i;
        d->seq = seq;
        seq += 1u + d->count;
    }
}

/* FAT: every file's chain is walked, so that a loop is known before anything is read. */
static int check_files(pcv_volume *v)
{
    uint32_t i;

    for (i = 0; i < v->nodes.n; i++) {
        pcv_node *n = pcv_node_at(v, i);
        uint32_t ck;
        int cut, r;

        if ((n->flags & PCV_F_DIR) != 0u || n->size == 0u)
            continue;
        r = pcv_fat_check(v, n->src, n->size, &v->walk_left, &ck, &cut);
        if (r < 0)
            return r;
        if (r == 0) {
            n->flags |= PCV_F_BAD;
            v->damaged += (n->flags & PCV_F_COUNTED) != 0u ? 0u : 1u;
        } else {
            n->ck = ck;
            v->damaged += cut && (n->flags & PCV_F_COUNTED) == 0u ? 1u : 0u;
        }
    }
    return PCV_OK;
}

/* ---- the walk --------------------------------------------------------------------------------------- */

int pcv_scan(pcv_volume *v)
{
    pcv_dir *root = (pcv_dir *)pcv_vec_push(v, &v->dirs);
    uint32_t d, items = 0;
    int r;

    if (root == NULL)
        return PCV_E_MEMORY;
    root->node = PCV_NO_DIR;
    root->id = 2; /* as on every HFS volume; its parent is 1 */
    root->parent = 1;
    r = pcv_visit(v, v->kind >= PCV_KIND_ISO9660 ? v->root_lba : v->kind == PCV_KIND_FAT32 ? v->root_cluster : 0u);
    if (r < 0)
        return r;
    for (d = 0; d < v->dirs.n; d++) {
        pcv_dir *dir = pcv_dir_at(v, d);
        uint32_t depth = dir->seq, i, n;

        v->dir_first = v->nodes.n;
        v->hashes.n = 0;
        v->dir_key = v->kind < PCV_KIND_ISO9660 ? dir->id
                     : d == 0u                  ? v->root_lba
                                                : pcv_node_at(v, dir->node)->src;
        if (d == 0u) {
            if (v->kind >= PCV_KIND_ISO9660)
                r = pcv_iso_dir(v, v->root_lba, v->root_len);
            else
                r = pcv_fat_dir(v, v->root_cluster, 1);
        } else {
            const pcv_node *self = pcv_node_at(v, dir->node);
            if (depth > PCV_MAX_DEPTH) {
                v->too_deep++; /* shown as an empty folder */
                r = PCV_OK;
            } else if (v->kind >= PCV_KIND_ISO9660) {
                r = pcv_iso_dir(v, self->src, self->size);
            } else {
                r = pcv_fat_dir(v, self->src, 0);
            }
        }
        if (r != PCV_OK)
            return r;
        r = pair_sidecars(v);
        if (r != PCV_OK)
            return r;
        n = v->nodes.n - v->dir_first;
        items += n;
        if (items > v->max_items)
            return PCV_E_TOO_MANY;
        if (d == 0u) {
            r = add_icon(v);
            if (r != PCV_OK)
                return r;
            n = v->nodes.n - v->dir_first;
        }
        r = sort_and_name(v, v->dir_first, n);
        if (r != PCV_OK)
            return r;
        dir->first = v->dir_first;
        dir->count = n;
        for (i = 0; i < n; i++) {
            pcv_node *node = pcv_node_at(v, v->dir_first + i);
            if ((node->flags & PCV_F_DIR) != 0u) {
                pcv_dir *sub = (pcv_dir *)pcv_vec_push(v, &v->dirs);
                if (sub == NULL)
                    return PCV_E_MEMORY;
                sub->node = v->dir_first + i;
                sub->id = node->id;
                sub->parent = dir->id;
                sub->seq = depth + 1u;
                node->extra = v->dirs.n - 1u;
            }
        }
    }
    if (v->kind < PCV_KIND_ISO9660) {
        r = check_files(v);
        if (r != PCV_OK)
            return r;
    }
    order_dirs(v);
    return PCV_OK;
}
