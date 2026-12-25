/* F-77: the overflow extent records of two files that exchange their contents move with the contents.
 *
 * Built into HFSFileSystem by goldenpatch (operation hfsfs_exchange_moves_extents); the words are in
 * ../hfs_exchange_extents.h, made by build.sh. ObjectExchange calls hfsxe_first in place of the catalog write of the
 * first file and hfsxe_second in place of that of the second; it holds the volume write lock and both object locks.
 * No global data, no library calls but the ones in veneers.S; r2 is HFSFileSystem's TOC throughout.
 *
 * An extent record's key is (file number, fork type, first block of the fork it describes). Both files' records are
 * read first; then
 *   1. a record that only one file has is inserted under the other file's number;
 *   2. where both files have a record with the same fork type and first block, each key gets the other's extents
 *      (replaced in place: a record is never inserted where one still is);
 *   3. the two catalog records are written;
 *   4. the records under the old keys that step 1 copied are deleted;
 *   5. the extents file is flushed, as D11E4 does after its own changes of that tree (truncate, extend, replace),
 *      and directly after it the catalog file, as the volume flush does. Both or neither: the extents tree alone on
 *      the disk would no longer agree with a catalog that is still only in the cache.
 * A failure in steps 1 to 4 puts the earlier ones back (errors while putting back are not handled), flushes both
 * files in the same way if the extents tree was touched, and is returned. A failed second catalog write also puts the first file's
 * record back here, so that this works without F-76. The results of the flushes are not used: after step 4 the files
 * are exchanged, ObjectExchange has to go on to move the open forks, and the volume flush writes the blocks later.
 * Neither file's flush lock is held at that point (nothing in ObjectExchange takes one), and each flush takes and
 * releases its own, so the two are never held together. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int i32;

enum { MOST = 1024 };

/* ObjectExchange's frame, from the record pointers it passes: offsets from its stack pointer. */
enum { OE_VOL = 64, OE_KEY_A = 88, OE_STATE = 148, OE_REC_A = 152, OE_KEY_B = 260, OE_REC_B = 324, OE_SAVED_A = 428 };
enum { REC_FILE_ID = 20, REC_DATA_THIRD = 84, REC_RSRC_THIRD = 96 };

#define ERR_IO ((i32)0xF500FFDC)   /* ioErr */
#define ERR_FULL ((i32)0xF500FFDE) /* dskFulErr: the extents file has too few free nodes */
#define ERR_MEM ((i32)0xF500FFD7)  /* mFulErr */
#define BT_END ((i32)0xF5000354)
#define BT_EMPTY ((i32)0xF500030A)
#define BT_NOT_FOUND ((i32)0xF5000361)

typedef struct {
    u8 hint[20];
    u8 key_length, fork, id[4], start[2];
    u8 rest[36];
} Iterator;
typedef struct {
    void *at;
    u32 size, count;
} Buffer;
typedef struct {
    u8 owner, fork;
    u16 start;
    u8 data[12];
} Entry;
typedef struct {
    u32 n, inserted, replaced, deleted;
    void *tree;
    u32 id[2];
    u8 saved_b[256];
    Entry e[MOST];
} State;

i32 v_search(void *tree, Iterator *at, Buffer *b, u16 *length, Iterator *out);
i32 v_iterate(void *tree, i32 op, Iterator *at, Buffer *b, u16 *length);
i32 v_insert(void *tree, Iterator *at, Buffer *b, u32 length);
i32 v_replace(void *tree, Iterator *at, Buffer *b, u32 length);
i32 v_delete(void *tree, Iterator *at);
i32 v_information(void *tree, i32 unused, void *out);
State *v_allocate(u32 size);
void v_free(void *p);
i32 v_catalog_search(void *catalog, const void *key, void *record);
i32 v_catalog_replace(void *catalog, const void *key, const void *record);
i32 v_flush_extents(void *volume);
i32 v_flush_system_file(void *fcb); /* SysBTreeFlush */

static u32 load32(const u8 *p) { return *(const u32 *)p; }

static __attribute__((noinline)) void set_key(Iterator *it, u32 id, u32 fork, u32 start)
{
    volatile u8 *p = (volatile u8 *)it;
    u32 i;
    for (i = 0; i < sizeof *it; i++)
        p[i] = 0;
    it->key_length = 7;
    it->fork = (u8)fork;
    p[22] = (u8)(id >> 24);
    p[23] = (u8)(id >> 16);
    p[24] = (u8)(id >> 8);
    p[25] = (u8)id;
    p[26] = (u8)(start >> 8);
    p[27] = (u8)start;
}

enum { PUT_INSERT, PUT_REPLACE, PUT_DELETE };

/* One change of the extents file: the key of (file `who`, e's fork and first block), with data. */
static __attribute__((noinline)) i32 change(State *s, i32 how, u32 who, const Entry *e, const u8 *data)
{
    Iterator it;
    Buffer b;
    u8 copy[12];
    u32 i;
    set_key(&it, s->id[who], e->fork, e->start);
    if (how == PUT_DELETE)
        return v_delete(s->tree, &it);
    for (i = 0; i < 12; i++)
        ((volatile u8 *)copy)[i] = data[i];
    b.at = copy;
    b.size = 12;
    b.count = 1;
    return how == PUT_INSERT ? v_insert(s->tree, &it, &b, 12) : v_replace(s->tree, &it, &b, 12);
}

/* The other file's entry with the same fork type and first block, or 0. */
static __attribute__((noinline)) const Entry *partner(const State *s, const Entry *e)
{
    u32 i;
    for (i = 0; i < s->n; i++) {
        const Entry *o = &s->e[i];
        if (o->owner != e->owner && o->fork == e->fork && o->start == e->start)
            return o;
    }
    return 0;
}

/* Every record of file `who`: both fork types, in key order. */
static __attribute__((noinline)) i32 collect(State *s, u32 who)
{
    u32 f;
    for (f = 0; f < 2; f++) {
        u32 fork = f ? 0xFF : 0;
        Iterator it;
        Buffer b;
        u8 data[12];
        u16 length;
        i32 err, first = 1;
        set_key(&it, s->id[who], fork, 0);
        b.at = data;
        b.size = 12;
        b.count = 1;
        err = v_search(s->tree, &it, &b, &length, &it);
        if (err != 0 && err != BT_NOT_FOUND) {
            if (err == BT_EMPTY)
                continue;
            return ERR_IO;
        }
        if (err != 0)
            first = 0;
        for (;;) {
            Entry *e;
            u32 i;
            if (!first) {
                err = v_iterate(s->tree, 1, &it, &b, &length);
                if (err == BT_END || err == BT_EMPTY || err == BT_NOT_FOUND)
                    break;
                if (err != 0)
                    return ERR_IO;
            }
            first = 0;
            if (it.key_length != 7 || it.fork != fork || load32(it.id) != s->id[who])
                break;
            if (length != 12)
                return ERR_IO;
            if (s->n >= MOST)
                return ERR_MEM;
            e = &s->e[s->n++];
            e->owner = (u8)who;
            e->fork = (u8)fork;
            e->start = (u16)(it.start[0] << 8 | it.start[1]);
            for (i = 0; i < 12; i++)
                ((volatile u8 *)e->data)[i] = data[i];
        }
    }
    return 0;
}

/* Puts back what steps 4, 2 and 1 did, in that order. Errors here cannot be helped. */
static __attribute__((noinline)) void undo(State *s)
{
    u32 i;
    for (i = 0; i < s->deleted; i++)
        if (!partner(s, &s->e[i]))
            (void)change(s, PUT_INSERT, s->e[i].owner, &s->e[i], s->e[i].data);
    for (i = 0; i < s->replaced; i++) {
        const Entry *o = partner(s, &s->e[i]);
        if (o)
            (void)change(s, PUT_REPLACE, s->e[i].owner ^ 1u, &s->e[i], o->data);
    }
    for (i = 0; i < s->inserted; i++)
        if (!partner(s, &s->e[i]))
            (void)change(s, PUT_DELETE, s->e[i].owner ^ 1u, &s->e[i], 0);
}

/* Reads both files' records and does steps 1 and 2. */
static __attribute__((noinline)) i32 prepare(State *s, void *catalog, u8 *oe)
{
    struct {
        u16 version, node_size, key_most, depth;
        u32 records, nodes, free, key_compare, more[3];
    } info;
    u32 i, alone = 0;
    i32 err;
    if (v_information(s->tree, 0, &info) != 0)
        return ERR_IO;
    if (info.records == 0)
        return 0;
    err = collect(s, 0);
    if (err == 0)
        err = collect(s, 1);
    if (err != 0 || s->n == 0)
        return err;
    for (i = 0; i < s->n; i++)
        if (!partner(s, &s->e[i]))
            alone++;
    /* Room for a new node at every insert, and for a deeper tree: decided before the first change. */
    if (info.free < alone + info.depth + 2u)
        return ERR_FULL;
    if (v_catalog_search(catalog, oe + OE_KEY_B, s->saved_b) != 0)
        return ERR_IO;
    for (i = 0; i < s->n; i++) {
        if (!partner(s, &s->e[i]) && change(s, PUT_INSERT, s->e[i].owner ^ 1u, &s->e[i], s->e[i].data) != 0)
            return ERR_IO;
        s->inserted = i + 1;
    }
    for (i = 0; i < s->n; i++) {
        if (partner(s, &s->e[i]) && change(s, PUT_REPLACE, s->e[i].owner ^ 1u, &s->e[i], s->e[i].data) != 0)
            return ERR_IO;
        s->replaced = i + 1;
    }
    return 0;
}

/* If this exchange changed the extents tree, or tried to: flushes the extents file, then the catalog file. The
 * results are not used (see above). Frees the state. */
static __attribute__((noinline)) void finish(State *s, u8 *oe)
{
    if (s->inserted | s->replaced | s->deleted) {
        u8 *volume = *(u8 **)(oe + OE_VOL);
        (void)v_flush_extents(volume);
        (void)v_flush_system_file(**(void ***)(volume + 40)); /* the catalog's control block */
    }
    v_free(s);
}

i32 hfsxe_first(void *catalog, const void *key, u8 *record)
{
    u8 *oe = record - OE_REC_A, *other = oe + OE_REC_B;
    State *s;
    i32 err;
    *(State **)(oe + OE_STATE) = 0;
    /* A fork with a free third extent in its catalog record has no records in the extents file. */
    if (!*(u16 *)(record + REC_DATA_THIRD) && !*(u16 *)(record + REC_RSRC_THIRD) &&
        !*(u16 *)(other + REC_DATA_THIRD) && !*(u16 *)(other + REC_RSRC_THIRD))
        return v_catalog_replace(catalog, key, record);
    s = v_allocate(sizeof *s);
    if (!s)
        return ERR_MEM;
    s->n = s->inserted = s->replaced = s->deleted = 0;
    s->tree = *(void **)(*(u8 **)(*(u8 **)(oe + OE_VOL) + 40) + 20);
    s->id[0] = load32(record + REC_FILE_ID);
    s->id[1] = load32(other + REC_FILE_ID);
    err = prepare(s, catalog, oe);
    if (err == 0)
        err = v_catalog_replace(catalog, key, record);
    if (err != 0 || s->n == 0) {
        if (err != 0)
            undo(s);
        finish(s, oe);
        return err;
    }
    *(State **)(oe + OE_STATE) = s;
    return 0;
}

i32 hfsxe_second(void *catalog, const void *key, u8 *record)
{
    u8 *oe = record - OE_REC_B;
    State *s = *(State **)(oe + OE_STATE);
    i32 err = v_catalog_replace(catalog, key, record);
    u32 i;
    if (err != 0) /* the first file's record was written; put it back */
        (void)v_catalog_replace(catalog, oe + OE_KEY_A, oe + OE_SAVED_A);
    if (!s)
        return err;
    if (err == 0)
        for (i = 0; i < s->n; i++) {
            if (!partner(s, &s->e[i]) && change(s, PUT_DELETE, s->e[i].owner, &s->e[i], 0) != 0) {
                /* both records back as they were */
                (void)v_catalog_replace(catalog, key, s->saved_b);
                (void)v_catalog_replace(catalog, oe + OE_KEY_A, oe + OE_SAVED_A);
                err = ERR_IO;
                break;
            }
            s->deleted = i + 1;
        }
    if (err != 0)
        undo(s);
    finish(s, oe);
    return err;
}
