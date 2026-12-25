/* F-76 and F-77: HFSFileSystem's ObjectExchange and SwapForkControlBlockLists, run by a small PowerPC interpreter
 * against a model of the catalog, the extents file, the fork control blocks, the locks and the block cache.
 *
 *   test_goldenpatch_hfs_exchange <image without the repairs, e.g. copland_b2_outer_banks.img>
 *
 * Every case runs twice, on the code as it is on the image and on the code with hfsfs_exchange_drops_cache: the
 * first run must show the fault, the second must not. What the model does for the File Manager's cache was read
 * from FSCommon (CacheCloseFork keeps a closed fork's blocks, CacheTrashForkBlks drops the open's own blocks,
 * CacheTrashRange finds blocks by volume, file number and fork tag).
 *
 * F-77 runs on the code with F-76 alone (must fail) and with hfsfs_exchange_moves_extents too. The extents file of
 * the model is a sorted list with the key order, the answers and the free node count of the B-tree routines; it has
 * no nodes, so splits and merges, which happen inside FSCommon, are not run here.
 * Portable C99; the image is only read. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "../../tools/host/goldenpatch/stage4b_test.h"

static int failures, checks;

static void check(int ok, const char *what, const char *which)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL (%s): %s\n", which, what);
    }
}

/* ------------------------------------------------------------------ memory */

#define MEM_SIZE 0x100000u
#define DATA 0x80000u /* model structures */
#define STACK_TOP 0xFF000u

static uint8_t mem[MEM_SIZE];
static uint32_t code_len;

static void die(const char *why, uint32_t at)
{
    printf("interpreter: %s at 0x%lX\n", why, (unsigned long)at);
    exit(1);
}

static uint32_t r8(uint32_t a)
{
    if (a >= MEM_SIZE)
        die("read outside", a);
    return mem[a];
}

static void w8(uint32_t a, uint32_t v)
{
    if (a >= MEM_SIZE)
        die("write outside", a);
    mem[a] = (uint8_t)v;
}

static uint32_t r16(uint32_t a) { return r8(a) << 8 | r8(a + 1u); }
static uint32_t r32(uint32_t a) { return r16(a) << 16 | r16(a + 2u); }
static void w16(uint32_t a, uint32_t v) { w8(a, v >> 8); w8(a + 1u, v); }
static void w32(uint32_t a, uint32_t v) { w16(a, v >> 16); w16(a + 2u, v); }

static void copy(uint32_t to, uint32_t from, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        w8(to + i, r8(from + i));
}

/* ------------------------------------------------------------------ the model */

enum { VOL = DATA, CATP = DATA + 0x100, MSG = DATA + 0x200, OBJ = DATA + 0x400, FORKS = DATA + 0x1000,
       FORK_SIZE = 0x80, NFORKS = 24, REC = DATA + 0x4000, KEYS = DATA + 0x5000, CCB = DATA + 0x5800, VCB = DATA + 0x100,
       EXTENTS = DATA + 0x5F00, POOL = 0xA0000, POOL_SIZE = 0x8000, ERR_IO = -36, ERR_MEM = -108 };

static uint32_t obj(int f) { return (uint32_t)(OBJ + f * 0x100); }
static uint32_t rec(int f) { return (uint32_t)(REC + f * 0x100); }
static const uint32_t cnid[2] = { 100u, 101u };

#define BS 512u
#define NBLK 256
static uint32_t disk[4096]; /* one word stands for a disk block */

typedef struct {
    int used, dirty, gen;
    uint32_t id, type, version, n, value;
} block;
static block cache[NBLK];
static int gen_next;
static int held[64];
static uint32_t lock_of[64];
static int nlocks, fork_used[NFORKS];
static int fail_flush, fail_replace, fail_create, replaces;

/* ------------------------------------------------------------------ the extents file */

typedef struct {
    uint32_t id;
    uint8_t fork, data[12];
    uint16_t start;
} xrec;
#define NX 1400
static xrec tree[NX];
static int ntree, pool_used, calls, fail_call, failed_call, free_nodes = 1900;
/* the extents tree, the catalog: changed and not flushed since. The tree was changed at all; the flushes, in order
 * ('E' extents, 'C' catalog); the failing call was a flush */
static int tree_dirty, catalog_dirty, tree_touched, tree_tried, flush_failed;
static char flushed[16];

static void note_flush(char which)
{
    size_t n = strlen(flushed);
    if (n + 1u < sizeof flushed)
        flushed[n] = which;
}

/* What the exchange owes: both flushes, extents first, if the tree was changed; none if no change was even tried.
 * A change that failed with nothing changed may be followed by both or by neither. */
static int flushes_wrong(void)
{
    if (!strcmp(flushed, "EC"))
        return !tree_tried;
    return flushed[0] != 0 || tree_touched;
}

static int xorder(const xrec *a, const xrec *b)
{
    if (a->id != b->id)
        return a->id < b->id ? -1 : 1;
    if (a->fork != b->fork)
        return a->fork < b->fork ? -1 : 1;
    return a->start == b->start ? 0 : a->start < b->start ? -1 : 1;
}

/* The key of a B-tree iterator (at +20) as a record. */
static xrec key_of(uint32_t it)
{
    xrec k;
    memset(&k, 0, sizeof k);
    if (r8(it + 20u) != 7u)
        die("an extent key that is not 7 long", it);
    k.fork = (uint8_t)r8(it + 21u);
    k.id = r32(it + 22u);
    k.start = (uint16_t)r16(it + 26u);
    return k;
}

static void key_put(uint32_t it, const xrec *k)
{
    w8(it + 20u, 7);
    w8(it + 21u, k->fork);
    w32(it + 22u, k->id);
    w16(it + 26u, k->start);
}

static int position(const xrec *k, int *equal)
{
    int i = 0;
    while (i < ntree && xorder(&tree[i], k) < 0)
        i++;
    *equal = i < ntree && !xorder(&tree[i], k);
    return i;
}

/* A record into the caller's buffer descriptor {address, size, count}. */
static void give(const xrec *x, uint32_t desc, uint32_t length_at)
{
    uint32_t i, at = r32(desc);
    for (i = 0; i < 12u; i++)
        w8(at + i, x->data[i]);
    w16(length_at, 12);
}

static void take(xrec *x, uint32_t desc, uint32_t length)
{
    uint32_t i, at = r32(desc);
    if (length != 12u)
        die("an extent record that is not 12 long", length);
    for (i = 0; i < 12u; i++)
        x->data[i] = (uint8_t)r8(at + i);
}

/* Every call that can fail counts; the fail_call'th one does. */
static int failing(void)
{
    if (++calls != fail_call)
        return 0;
    failed_call = 1;
    return 1;
}

static int lock_index(uint32_t cb)
{
    int i;
    for (i = 0; i < nlocks; i++)
        if (lock_of[i] == cb)
            return i;
    lock_of[nlocks] = cb;
    held[nlocks] = 0;
    return nlocks++;
}

/* The control block locks are taken as not recursive: a second request would hang. */
static void lock(uint32_t cb)
{
    int i = lock_index(cb);
    if (held[i])
        die("lock requested while held", cb);
    held[i] = 1;
}

static void unlock(uint32_t cb)
{
    int i = lock_index(cb);
    if (!held[i])
        die("lock released that is not held", cb);
    held[i] = 0;
}

static int locked(uint32_t cb) { return held[lock_index(cb)]; }

static void q_init(uint32_t h) { w32(h, h); w32(h + 4u, h); }
static int q_empty(uint32_t h) { return r32(h) == h; }

static void q_append(uint32_t h, uint32_t e)
{
    uint32_t last = r32(h + 4u);
    w32(e, h);
    w32(e + 4u, last);
    w32(last, e);
    w32(h + 4u, e);
}

static void q_remove(uint32_t e)
{
    uint32_t next = r32(e), prev = r32(e + 4u);
    w32(prev, next);
    w32(next + 4u, prev);
}

static uint32_t q_take(uint32_t h)
{
    uint32_t e = r32(h);
    if (e == h)
        return 0;
    q_remove(e);
    return e;
}

static uint32_t fork_obj(uint32_t f) { return r32(f + 0x3Cu); }
static uint32_t obj_id(uint32_t o) { return r32(r32(o + 0x28u) + 0x3Cu); }
static uint32_t rec_of(uint32_t o) { return obj_id(o) == cnid[0] ? rec(0) : rec(1); }

static uint32_t new_fork(void)
{
    int i;
    for (i = 0; i < NFORKS; i++)
        if (!fork_used[i]) {
            uint32_t f = (uint32_t)(FORKS + i * FORK_SIZE);
            fork_used[i] = 1;
            memset(mem + f, 0, FORK_SIZE);
            q_init(f + 0x34u);
            w32(f + 0x28u, f + 0x70u); /* extents */
            return f;
        }
    die("out of fork blocks", 0);
    return 0;
}

static void free_fork(uint32_t f)
{
    if (locked(f))
        unlock(f);
    q_remove(f);
    fork_used[(f - FORKS) / FORK_SIZE] = 0;
}

/* InitForkCB: the lengths and first extent of the fork's type, from a catalog record. */
static void init_fork(uint32_t f, uint32_t record)
{
    uint32_t data = r16(f + 0x46u) == 1u;
    w32(f + 0x4Cu, 0);
    w32(f + 0x50u, r32(record + (data ? 0x1Au : 0x24u)));
    w32(f + 0x54u, 0);
    w32(f + 0x58u, r32(record + (data ? 0x1Eu : 0x28u)));
    copy(r32(f + 0x28u), record + (data ? 0x4Au : 0x56u), 12);
}

static uint32_t start_of(uint32_t f) { return r16(r32(f + 0x28u)); }

static block *find(uint32_t id, uint32_t type, uint32_t version, uint32_t n)
{
    int i;
    for (i = 0; i < NBLK; i++)
        if (cache[i].used && cache[i].id == id && cache[i].type == type && cache[i].version == version &&
            cache[i].n == n)
            return &cache[i];
    return NULL;
}

/* CacheOpenFork: the key's file number is the object's now. */
static void cache_open(uint32_t f)
{
    uint32_t c = CCB + (f - FORKS) / FORK_SIZE * 16u;
    w32(c, obj_id(fork_obj(f)));
    w32(c + 4u, (uint32_t)++gen_next);
    w32(c + 8u, BS);
    w32(f + 0x60u, c);
}
static uint32_t ccb_id(uint32_t f) { return r32(r32(f + 0x60u)); }
static int ccb_gen(uint32_t f) { return (int)r32(r32(f + 0x60u) + 4u); }

static block *cached(uint32_t f, uint32_t n)
{
    block *b = find(ccb_id(f), r16(f + 0x46u), r16(f + 0x44u), n);
    int i;
    if (b) {
        b->gen = ccb_gen(f);
        return b;
    }
    for (i = 0; i < NBLK && cache[i].used; i++)
        ;
    if (i == NBLK)
        die("cache full", 0);
    b = &cache[i];
    b->used = 1;
    b->dirty = 0;
    b->gen = ccb_gen(f);
    b->id = ccb_id(f);
    b->type = r16(f + 0x46u);
    b->version = r16(f + 0x44u);
    b->n = n;
    b->value = disk[start_of(f) + n];
    return b;
}

static int flush_fork(uint32_t f)
{
    int i;
    if (!r32(f + 0x60u))
        return 0;
    if (fail_flush)
        return ERR_IO;
    for (i = 0; i < NBLK; i++)
        if (cache[i].used && cache[i].dirty && cache[i].id == ccb_id(f) && cache[i].type == r16(f + 0x46u) &&
            cache[i].version == r16(f + 0x44u)) {
            disk[start_of(f) + cache[i].n] = cache[i].value;
            cache[i].dirty = 0;
        }
    return 0;
}

static void trash_open_queue(uint32_t f)
{
    int i;
    for (i = 0; i < NBLK; i++)
        if (cache[i].used && cache[i].id == ccb_id(f) && cache[i].type == r16(f + 0x46u) &&
            cache[i].version == r16(f + 0x44u) && cache[i].gen == ccb_gen(f))
            cache[i].used = 0;
}

static void close_fork_cache(uint32_t f)
{
    (void)flush_fork(f);
    w32(f + 0x60u, 0); /* the blocks stay */
}

static int trash_range(uint32_t f, uint32_t len)
{
    int i;
    if (!r32(f + 0x60u))
        die("CacheTrashRange on a fork that is not open", f);
    for (i = 0; i < NBLK; i++)
        if (cache[i].used && cache[i].id == ccb_id(f) && cache[i].type == r16(f + 0x46u) &&
            cache[i].version == r16(f + 0x44u) && cache[i].n < len / BS) {
            if (cache[i].dirty)
                die("a dirty block dropped", f);
            cache[i].used = 0;
        }
    return 0;
}

/* FlushForkFileCB: a fork (and object) marked changed writes its lengths into the object's record. */
static int flush_fork_cb(uint32_t f, uint32_t o)
{
    uint32_t record, data;
    if (!locked(o) || !locked(f) || !locked(VOL))
        die("FlushForkFileCB without its locks", f);
    if (!(r32(f + 0x2Cu) & 1u))
        return 0;
    record = rec_of(o);
    data = r16(f + 0x46u) == 1u;
    w32(record + (data ? 0x1Au : 0x24u), r32(f + 0x50u));
    w32(record + (data ? 0x1Eu : 0x28u), r32(f + 0x58u));
    copy(record + (data ? 0x4Au : 0x56u), r32(f + 0x28u), 12);
    w32(f + 0x2Cu, r32(f + 0x2Cu) & ~1u);
    return 0;
}

static int grab(uint32_t o, uint32_t tag, uint32_t cb_at, uint32_t existed_at)
{
    uint32_t f;
    w8(existed_at, 0);
    for (f = r32(o + 0x38u); f != o + 0x38u; f = r32(f))
        if (r32(f + 0x44u) == r32(tag) && r32(f + 0x48u) == r32(tag + 4u)) {
            w8(existed_at, 1);
            w32(cb_at, f);
            lock(f);
            lock(o);
            return 0;
        }
    if (fail_create)
        return ERR_MEM;
    f = new_fork();
    w32(f + 0x44u, r32(tag));
    w32(f + 0x48u, r32(tag + 4u));
    w32(f + 0x3Cu, o);
    lock(f);
    lock(o);
    q_append(o + 0x38u, f);
    w32(cb_at, f);
    return 0;
}

static void clean_up(uint32_t f, uint32_t o, uint32_t existed)
{
    if (existed) {
        unlock(f);
    } else {
        if (r32(f + 0x60u))
            close_fork_cache(f);
        free_fork(f);
    }
    unlock(o);
}

/* AcquireObjectCBWriteLocks / ReleaseObjectCBWriteLocks: every fork block of the object, then the object. */
static void object_locks(uint32_t o, int take)
{
    uint32_t f;
    for (f = r32(o + 0x38u); f != o + 0x38u; f = r32(f))
        take ? lock(f) : unlock(f);
    take ? lock(o) : unlock(o);
}

/* ------------------------------------------------------------------ the interpreter */

static uint32_t g[32], lr;
static int cr_f[8][2]; /* each condition field: less than, equal */
static uint32_t ctr, ca;
static uint32_t stub_from, first_code_len; /* first_code_len: of the image as it is */

static void cmp_set(uint32_t field, int lt, int eq)
{
    cr_f[field][0] = lt;
    cr_f[field][1] = eq;
}

/* A call out of the two functions and the new code: the File Manager's other routines. */
static void external(uint32_t to)
{
    int ret = 0, equal = 0, at;
    xrec k;
    if (to >= 0x21A00u)
        w32(g[1] + 20u, g[2]); /* what the glue does with the caller's TOC */
    switch (to) {
    case 0x21DAC:                                     /* BTSearchRecord(file, at, buffer, length, out) */
        k = key_of(g[4]);
        at = position(&k, &equal);
        if (failing()) {
            ret = ERR_IO;
        } else if (equal) {
            give(&tree[at], g[5], g[6]);
            key_put(g[7], &tree[at]);
        } else {
            key_put(g[7], &k);
            ret = (int)0xF5000361u;
        }
        break;
    case 0x21D4C:                                     /* BTIterateRecord(file, next, at, buffer, length) */
        k = key_of(g[5]);
        at = position(&k, &equal);
        at += equal;
        if (g[4] != 1u)
            die("an iteration other than the next record", g[4]);
        if (failing()) {
            ret = ERR_IO;
        } else if (at >= ntree) {
            ret = (int)0xF5000354u;
        } else {
            give(&tree[at], g[6], g[7]);
            key_put(g[5], &tree[at]);
        }
        break;
    case 0x21E24:                                     /* BTInsertRecord(file, at, buffer, length) */
        tree_tried = 1;
        k = key_of(g[4]);
        at = position(&k, &equal);
        if (equal)
            die("a record inserted where one still is", k.id);
        if (failing()) {
            ret = (int)0xF5000302u;
        } else {
            if (ntree >= NX)
                die("extents file full", 0);
            memmove(&tree[at + 1], &tree[at], (size_t)(ntree - at) * sizeof tree[0]);
            ntree++;
            take(&k, g[5], g[6]);
            tree[at] = k;
            tree_dirty = tree_touched = 1;
        }
        break;
    case 0x21F8C:                                     /* BTReplaceRecord(file, at, buffer, length) */
        tree_tried = 1;
        k = key_of(g[4]);
        at = position(&k, &equal);
        if (failing())
            ret = ERR_IO;
        else if (!equal)
            die("a record replaced that is not there", k.id);
        else {
            take(&tree[at], g[5], g[6]);
            tree_dirty = tree_touched = 1;
        }
        break;
    case 0x21ECC:                                     /* BTDeleteRecord(file, at) */
        tree_tried = 1;
        k = key_of(g[4]);
        at = position(&k, &equal);
        if (failing()) {
            ret = ERR_IO;
        } else if (!equal) {
            die("a record deleted that is not there", k.id);
        } else {
            ntree--;
            memmove(&tree[at], &tree[at + 1], (size_t)(ntree - at) * sizeof tree[0]);
            tree_dirty = tree_touched = 1;
        }
        break;
    case 0x21AAC:                                     /* BTGetInformation(file, 0, out) */
        if (g[3] != EXTENTS)
            die("not the extents file", g[3]);
        if (failing()) {
            ret = ERR_IO;
        } else {
            w16(g[5] + 6u, 3);
            w32(g[5] + 8u, (uint32_t)ntree);
            w32(g[5] + 16u, (uint32_t)free_nodes);
        }
        break;
    case 0x21B0C:                                     /* PoolAllocate(pool, size, 1) */
        if (g[4] > POOL_SIZE || pool_used)
            die("allocation", g[4]);
        if (!failing()) {
            pool_used = 1;
            memset(mem + POOL, 0xA5, POOL_SIZE);
            ret = POOL;
        }
        break;
    case 0x21A94:                                     /* PoolDeallocate */
        if (g[3] != POOL || !pool_used)
            die("free of something else", g[3]);
        pool_used = 0;
        break;
    case 0x1BEE0:                                     /* FlushExtents(volume) */
        if (g[3] != VOL)
            die("a flush of another volume", g[3]);
        note_flush('E');
        if (failing()) {
            flush_failed = 1;
            ret = ERR_IO;
        } else {
            tree_dirty = 0;
        }
        break;
    case 0x1FDC8:                                     /* SysBTreeFlush(control block) */
        if (g[3] != CATP + 8u)
            die("a flush of something other than the catalog", g[3]);
        note_flush('C');
        if (failing()) {
            flush_failed = 1;
            ret = ERR_IO;
        } else {
            catalog_dirty = 0;
        }
        break;
    case 0x22064: lock(g[3]); break;                  /* CBRequestWriteLock */
    case 0x21B24: unlock(g[3]); break;                /* CBReleaseWriteLock */
    case 0x1E364: break;                              /* CheckVolumeLock */
    case 0x1E3D8: break;                              /* CheckObjectLock */
    case 0x114C8:                                     /* CatalogSearchRecord(catalog, key, record) */
        if (failing())
            ret = ERR_IO;
        else
            copy(g[5], r32(g[4]) == cnid[0] ? rec(0) : rec(1), 102);
        break;
    case 0x109A4:                                     /* CatalogReplaceRecord(catalog, key, record) */
        if (++replaces == fail_replace || failing())
            ret = ERR_IO;
        else {
            uint32_t to = r32(g[4]) == cnid[0] ? rec(0) : rec(1);
            /* a write of what the record holds already (F-76's second restore) leaves nothing to flush */
            catalog_dirty |= memcmp(mem + to, mem + g[5], 102) != 0;
            copy(to, g[5], 102);
        }
        break;
    case 0x58D4: object_locks(g[3], 1); break;
    case 0x5A1C: object_locks(g[3], 0); break;
    case 0x1D6F0: ret = flush_fork_cb(g[3], g[4]); break;
    case 0x21F14: ret = flush_fork(g[3]); break;      /* CacheFlushFork */
    case 0x220DC: trash_open_queue(g[3]); break;      /* CacheTrashForkBlks */
    case 0x221B4: close_fork_cache(g[3]); break;      /* CacheCloseFork */
    case 0x21D64: cache_open(g[3]); break;            /* CacheOpenFork */
    case 0x219D4:                                     /* CacheTrashRange(fork, S64 offset, length) */
        if (g[4] || g[5])
            die("CacheTrashRange not from the start", to);
        ret = trash_range(g[3], g[6]);
        break;
    case 0xAFF0: ret = grab(g[3], g[4], g[5], g[6]); break;
    case 0xB1A8: clean_up(g[3], g[4], g[5] & 0xFFu); break;
    case 0x1E098: init_fork(g[3], g[4]); break;
    case 0x220F4: q_init(g[3]); break;
    case 0x2210C: ret = (int)q_take(g[3]); break;
    case 0x22124: q_append(g[3], g[4]); break;
    case 0x21AF4: ret = q_empty(g[3]); break;
    case 0x21FBC: copy(g[4], g[3], g[5]); break;      /* BlockCopy(from, to, length) */
    default:
        die(to == 0x21C74 ? "DebugStr from the call" : "a call to an unknown routine, call", lr - 4u);
    }
    {
        int r;
        for (r = 4; r <= 12; r++)
            g[r] = 0xBAD00000u | (uint32_t)r;
        g[0] = ctr = 0xBAD00000u;
        cr_f[0][0] = cr_f[0][1] = cr_f[1][0] = cr_f[1][1] = cr_f[5][0] = cr_f[5][1] = 1;
        if (to >= 0x21A00u)
            g[2] = 0xBAD00002u;
    }
    g[3] = (uint32_t)ret;
}

static int inside(uint32_t a)
{
    return (a >= 0x5B74u && a < 0x6618u) || (a >= stub_from && a < code_len);
}

static void run(uint32_t pc)
{
    const uint32_t done = 0xFFFFFFFCu;
    unsigned long steps = 0;
    lr = done;
    g[1] = STACK_TOP;
    g[2] = DATA + 0x8000u;
    while (pc != done) {
        uint32_t w, op, d, a, b, x, next = pc + 4u, k;
        int32_t simm;
        if (!inside(pc) || ++steps > 2000000u) /* the largest shape, undone, is several passes of an O(n^2) scan */
            die("ran away", pc);
        w = r32(pc);
        op = w >> 26;
        d = (w >> 21) & 31u;
        a = (w >> 16) & 31u;
        b = (w >> 11) & 31u;
        x = (w >> 1) & 0x3FFu;
        simm = (int16_t)(w & 0xFFFFu);
#define EA (((a) ? g[a] : 0u) + (uint32_t)simm)
        switch (op) {
        case 8: ca = (uint32_t)simm >= g[a]; g[d] = (uint32_t)simm - g[a]; break;          /* subfic */
        case 10: cmp_set(d >> 2, g[a] < (w & 0xFFFFu), g[a] == (w & 0xFFFFu)); break;    /* cmplwi */
        case 11: cmp_set(d >> 2, (int32_t)g[a] < simm, (int32_t)g[a] == simm); break;    /* cmpwi */
        case 12: x = g[a]; g[d] = x + (uint32_t)simm; ca = g[d] < x; break;               /* addic */
        case 13: x = g[a]; g[d] = x + (uint32_t)simm; ca = g[d] < x; cmp_set(0, (int32_t)g[d] < 0, g[d] == 0); break;
        case 14: g[d] = EA; break;                                                       /* addi, li */
        case 15: g[d] = ((a) ? g[a] : 0u) + ((w & 0xFFFFu) << 16); break;                /* addis */
        case 16: {                                                                        /* bc */
            uint32_t bit = a & 3u, field = a >> 2;
            int lt, eq, value, take = 1;
            if (bit == 3u)
                die("condition bit", pc);
            lt = cr_f[field][0];
            eq = cr_f[field][1];
            value = bit == 0 ? lt : bit == 2 ? eq : !lt && !eq;
            if (!(d & 4u))
                take = (--ctr != 0u) != !!(d & 2u);
            if (take && ((d & 16u) || value == !!(d & 8u)))
                next = pc + (uint32_t)(int32_t)(int16_t)(w & 0xFFFCu);
            break;
        }
        case 18: {                                                                        /* b, bl */
            uint32_t to = pc + (uint32_t)(((int32_t)(w << 6) >> 6) & ~3);
            if (w & 1u)
                lr = pc + 4u;
            if (inside(to)) {
                next = to;
            } else {
                external(to);
                if (!(w & 1u))
                    die("a tail call", pc);
            }
            break;
        }
        case 19:
            if (x != 16u)
                die("unknown instruction", pc);
            next = lr;
            break;
        case 21: {                                                                        /* rlwinm */
            uint32_t sh = b, mb = (w >> 6) & 31u, me = (w >> 1) & 31u, rot, mask = 0;
            rot = sh ? g[d] << sh | g[d] >> (32u - sh) : g[d];
            for (k = mb;; k = (k + 1u) & 31u) {
                mask |= 0x80000000u >> k;
                if (k == me)
                    break;
            }
            g[a] = rot & mask;
            if (w & 1u)
                cmp_set(0, (int32_t)g[a] < 0, g[a] == 0);
            break;
        }
        case 24: g[a] = g[d] | (w & 0xFFFFu); break;                                     /* ori, nop */
        case 26: g[a] = g[d] ^ (w & 0xFFFFu); break;                                     /* xori */
        case 27: g[a] = g[d] ^ (w & 0xFFFFu) << 16; break;                               /* xoris */
        case 28: g[a] = g[d] & (w & 0xFFFFu); cmp_set(0, 0, g[a] == 0); break;           /* andi. */
        case 31:
            switch (x) {
            case 0: cmp_set(d >> 2, (int32_t)g[a] < (int32_t)g[b], g[a] == g[b]); break;
            case 23: g[d] = r32(g[a] + g[b]); break;
            case 26: /* cntlzw */
                for (k = 0; k < 32u && !(g[d] & 0x80000000u >> k); k++)
                    ;
                g[a] = k;
                if (w & 1u)
                    cmp_set(0, 0, k == 0);
                break;
            case 202: k = g[a]; g[d] = k + ca; ca = g[d] < k; break;                     /* addze */
            case 32: cmp_set(d >> 2, g[a] < g[b], g[a] == g[b]); break;
            case 151: w32(g[a] + g[b], g[d]); break;
            case 266: g[d] = g[a] + g[b]; break;
            case 279: g[d] = r16(g[a] + g[b]); break;
            case 339: g[d] = lr; break;
            case 407: w16(g[a] + g[b], g[d]); break;
            case 444:
                g[a] = g[d] | g[b];
                if (w & 1u)
                    cmp_set(0, (int32_t)g[a] < 0, g[a] == 0);
                break;
            case 467:                                                                     /* mtlr, mtctr */
                if (a == 8u)
                    lr = g[d];
                else if (a == 9u)
                    ctr = g[d];
                else
                    die("unknown instruction", pc);
                break;
            default: die("unknown instruction", pc);
            }
            break;
        case 32: g[d] = r32(EA); break;
        case 34: g[d] = r8(EA); break;
        case 36: w32(EA, g[d]); break;
        case 37: w32(EA, g[d]); g[a] = EA; break;
        case 38: w8(EA, g[d]); break;
        case 40: g[d] = r16(EA); break;
        case 42: g[d] = (uint32_t)(int32_t)(int16_t)r16(EA); break;
        case 44: w16(EA, g[d]); break;
        case 46: for (k = d; k < 32u; k++) g[k] = r32(EA + 4u * (k - d)); break;
        case 47: for (k = d; k < 32u; k++) w32(EA + 4u * (k - d), g[k]); break;
        default: die("unknown instruction", pc);
        }
#undef EA
        pc = next;
    }
}

/* ------------------------------------------------------------------ the two files */

/* File 0 holds content 1 (data) and 2 (resource), file 1 holds 3 and 4; block n of content c reads c<<8 | n. */
static const uint32_t blocks[2][2] = { { 3u, 2u }, { 5u, 4u } };
static uint32_t start_block(int file, int type) { return (uint32_t)(16 + file * 64 + type * 32); }

static void world(void)
{
    int f, t;
    uint32_t n;
    memset(mem + DATA, 0, 0x10000);
    memset(disk, 0, sizeof disk);
    memset(cache, 0, sizeof cache);
    memset(fork_used, 0, sizeof fork_used);
    memset(tree, 0, sizeof tree);
    ntree = pool_used = calls = fail_call = failed_call = 0;
    tree_dirty = catalog_dirty = tree_touched = tree_tried = flush_failed = 0;
    memset(flushed, 0, sizeof flushed);
    free_nodes = 1900;
    nlocks = 0;
    gen_next = 0;
    fail_flush = fail_replace = fail_create = replaces = 0;
    w32(VOL + 0x28u, VCB);
    w32(VCB, CATP + 8u);
    w32(VCB + 20u, EXTENTS);
    for (f = 0; f < 2; f++) {
        w32(obj(f) + 0x28u, (uint32_t)(KEYS + f * 0x80));
        w32((uint32_t)(KEYS + f * 0x80), cnid[f]); /* the first word of the key, as the model reads it back */
        w32((uint32_t)(KEYS + f * 0x80) + 0x3Cu, cnid[f]);
        w32(obj(f) + 0x34u, 0x10u);
        q_init(obj(f) + 0x38u);
        w32(obj(f) + 0x40u, VOL);
        w32(obj(f) + 0x44u, cnid[f]); /* must differ, or ObjectExchange refuses: the same object */
        w8(rec(f), 2);
        w32(rec(f) + 0x14u, cnid[f]);
        for (t = 0; t < 2; t++) {
            uint32_t len = blocks[f][t] * BS;
            w32(rec(f) + (t ? 0x24u : 0x1Au), len - 12u);
            w32(rec(f) + (t ? 0x28u : 0x1Eu), len);
            w16(rec(f) + (t ? 0x56u : 0x4Au), start_block(f, t));
            w16(rec(f) + (t ? 0x58u : 0x4Cu), blocks[f][t]);
            for (n = 0; n < 16u; n++)
                disk[start_block(f, t) + n] = (uint32_t)(1 + f * 2 + t) << 8 | n;
        }
    }
    /* the message: word at +6 = the offset of the parameters */
    w16(MSG + 6u, 0x20u);
    w32(MSG + 0x20u + 0xCu, VOL);
    w32(MSG + 0x20u + 0x14u, obj(0));
    w32(MSG + 0x20u + 0x18u, obj(1));
}

/* Open a fork as StreamOpenFork does (with a stream, so SwapForkControlBlockLists opens its cache again). */
static uint32_t open_fork(int file, int type, uint32_t version)
{
    static uint32_t streams;
    uint32_t f = new_fork(), s = DATA + 0x6000u + (streams++ % 32u) * 0x40u;
    w32(f + 0x44u, version << 16 | (uint32_t)type);
    w32(f + 0x3Cu, obj(file));
    init_fork(f, rec(file));
    q_append(obj(file) + 0x38u, f);
    q_append(f + 0x34u, s);
    cache_open(f);
    return f;
}

static void close_fork(uint32_t f)
{
    lock(VOL);
    lock(f);
    lock(fork_obj(f));
    (void)flush_fork_cb(f, fork_obj(f));
    close_fork_cache(f);
    unlock(fork_obj(f));
    free_fork(f);
    unlock(VOL);
}

/* The content the fork's blocks give: its number if every block is that content's, else 0. */
static uint32_t content(uint32_t f)
{
    uint32_t n, count = r32(f + 0x58u) / BS, c = 0;
    for (n = 0; n < count; n++) {
        uint32_t v = cached(f, n)->value;
        if ((v & 0xFFu) != n || (c && v >> 8 != c))
            return 0;
        c = v >> 8;
    }
    return c;
}

/* Open, read all, close. */
static uint32_t read_file(int file, int type)
{
    uint32_t f = open_fork(file, type, 2), c = content(f);
    close_fork(f);
    return c;
}

static void read_all(void)
{
    int f, t;
    for (f = 0; f < 2; f++)
        for (t = 1; t <= 2; t++)
            (void)read_file(f, t);
}

static int exchange(void)
{
    int i;
    g[3] = MSG;
    run(0x6170u);
    for (i = 0; i < nlocks; i++)
        check(!held[i] || (lock_of[i] >= FORKS && lock_of[i] < FORKS + NFORKS * FORK_SIZE &&
                           !fork_used[(lock_of[i] - FORKS) / FORK_SIZE]),
              "a lock is still held after the exchange", "both");
    return (int)g[3];
}

static int fork_count(void)
{
    int i, n = 0;
    for (i = 0; i < NFORKS; i++)
        n += fork_used[i];
    return n;
}

/* ------------------------------------------------------------------ the cases; each returns the number of faults */

static int case_closed(void)
{
    int bad = 0, f, t;
    world();
    read_all();
    bad += exchange() != 0;
    for (f = 0; f < 2; f++)
        for (t = 1; t <= 2; t++)
            bad += read_file(f, t) != (uint32_t)(1 + (1 - f) * 2 + t - 1);
    bad += fork_count() != 0;
    return bad;
}

/* Three times, with reads in between (a shorter and a longer fork take turns in the same file number). */
static int case_thrice(void)
{
    int bad = 0, i;
    world();
    for (i = 0; i < 3; i++) {
        read_all();
        bad += exchange() != 0;
    }
    bad += read_file(0, 1) != 3u;
    bad += read_file(1, 1) != 1u;
    return bad;
}

/* A reference open during the exchange follows its content; an earlier open had left blocks behind. */
static int case_open(void)
{
    uint32_t ref, other;
    int bad = 0;
    world();
    read_all(); /* earlier opens */
    ref = open_fork(0, 1, 2);
    (void)cached(ref, 0);
    other = open_fork(1, 2, 2);
    bad += exchange() != 0;
    bad += content(ref) != 1u;
    bad += content(other) != 4u;
    bad += fork_obj(ref) != obj(1) || fork_obj(other) != obj(0);
    bad += read_file(0, 1) != 3u;
    bad += read_file(0, 2) != 4u;
    bad += read_file(1, 2) != 2u;
    close_fork(ref);
    close_fork(other);
    bad += read_file(1, 1) != 1u;
    bad += fork_count() != 0;
    return bad;
}

/* A fork open for writing: a changed block and a longer end of file, not yet written when the exchange comes. */
static int case_dirty(void)
{
    uint32_t ref;
    block *b;
    int bad = 0;
    world();
    ref = open_fork(0, 1, 2);
    b = cached(ref, 1);
    b->value = 0x7001u;
    b->dirty = 1;
    w32(ref + 0x50u, 4u * BS - 5u);
    w32(ref + 0x58u, 4u * BS);
    b = cached(ref, 3);
    b->value = 0x103u;
    b->dirty = 1;
    w32(ref + 0x2Cu, 1u);
    bad += exchange() != 0;
    close_fork(ref);
    /* file 1 holds what file 0 held, with the changes; file 0 holds file 1's content, untouched */
    bad += r32(rec(1) + 0x1Au) != 4u * BS - 5u || r16(rec(1) + 0x4Au) != start_block(0, 0);
    bad += r32(rec(0) + 0x1Au) != 5u * BS - 12u || r16(rec(0) + 0x4Au) != start_block(1, 0);
    bad += disk[start_block(0, 0) + 1] != 0x7001u || disk[start_block(0, 0) + 3] != 0x103u;
    bad += disk[start_block(1, 0) + 1] != 0x301u;
    return bad;
}

/* A changed block in a fork of the SECOND file, and its resource fork open too. */
static int case_dirty_b(void)
{
    uint32_t ref, res;
    block *b;
    int bad = 0;
    world();
    ref = open_fork(1, 1, 2);
    res = open_fork(1, 2, 2);
    b = cached(ref, 4);
    b->value = 0x7004u;
    b->dirty = 1;
    (void)cached(res, 0);
    w32(ref + 0x50u, 6u * BS - 7u);
    w32(ref + 0x58u, 6u * BS);
    w32(ref + 0x2Cu, 1u);
    bad += exchange() != 0;
    bad += content(res) != 4u || fork_obj(res) != obj(0) || fork_obj(ref) != obj(0);
    close_fork(ref);
    close_fork(res);
    bad += r32(rec(0) + 0x1Au) != 6u * BS - 7u || r16(rec(0) + 0x4Au) != start_block(1, 0);
    bad += r16(rec(1) + 0x4Au) != start_block(0, 0) || disk[start_block(1, 0) + 4] != 0x7004u;
    bad += read_file(1, 1) != 1u;
    return bad;
}

/* A physical length that ends inside a cache block: that block is dropped too. */
static int case_part_block(void)
{
    int bad = 0, f;
    world();
    for (f = 0; f < 2; f++)
        w32(rec(f) + 0x1Eu, blocks[f][0] * BS - 100u);
    for (f = 0; f < 2; f++) {
        uint32_t ref = open_fork(f, 1, 2), n;
        for (n = 0; n < blocks[f][0]; n++)
            (void)cached(ref, n);
        close_fork(ref);
    }
    bad += exchange() != 0;
    for (f = 0; f < 2; f++) {
        uint32_t ref = open_fork(f, 1, 2), n;
        for (n = 0; n < blocks[!f][0]; n++)
            bad += cached(ref, n)->value != ((uint32_t)(1 + !f * 2) << 8 | n);
        close_fork(ref);
    }
    return bad;
}

/* Part of a block written after the exchange: the block's other bytes must be the new content's. */
static int case_write_after(void)
{
    uint32_t ref;
    block *b;
    int bad = 0;
    world();
    read_all();
    bad += exchange() != 0;
    ref = open_fork(0, 1, 2);
    b = cached(ref, 0);
    b->value |= 0x10000u; /* "ten bytes" */
    b->dirty = 1;
    close_fork(ref);
    bad += disk[start_block(1, 0)] != 0x10300u;
    bad += disk[start_block(0, 0)] != 0x100u;
    return bad;
}

static int records_unchanged(const uint8_t before[2][102])
{
    return memcmp(before[0], mem + rec(0), 102) == 0 && memcmp(before[1], mem + rec(1), 102) == 0;
}

static void save_records(uint8_t before[2][102])
{
    memcpy(before[0], mem + rec(0), 102);
    memcpy(before[1], mem + rec(1), 102);
}

/* An I/O error while the open fork is written, and no memory for a fork block: nothing is swapped. */
static int case_flush_error(int no_memory)
{
    uint8_t before[2][102];
    uint32_t ref = 0;
    block *b;
    int bad = 0;
    world();
    read_all();
    if (!no_memory) {
        ref = open_fork(0, 1, 2);
        b = cached(ref, 0);
        b->value = 0x7000u;
        b->dirty = 1;
        fail_flush = 1;
    } else {
        fail_create = 1;
    }
    save_records(before);
    bad += exchange() == 0;
    bad += !records_unchanged(before);
    fail_flush = fail_create = 0;
    if (ref) {
        bad += cached(ref, 0)->value != 0x7000u || !cached(ref, 0)->dirty; /* the block is not lost */
        bad += fork_obj(ref) != obj(0);
        close_fork(ref);
        bad += disk[start_block(0, 0)] != 0x7000u;
    } else {
        bad += fork_count() != 0;
    }
    return bad;
}

/* The second record cannot be written: the first is put back. */
static int case_replace_error(void)
{
    uint8_t before[2][102];
    int bad = 0;
    world();
    read_all();
    save_records(before);
    fail_replace = 2;
    bad += exchange() != ERR_IO;
    bad += !records_unchanged(before);
    bad += read_file(0, 1) != 1u || read_file(1, 1) != 3u;
    return bad;
}

/* The same without open forks or F-76: the records only. */
static int case_replace_error_records(void)
{
    uint8_t before[2][102];
    world();
    save_records(before);
    fail_replace = 2;
    return (exchange() != ERR_IO) + !records_unchanged(before) + (flushed[0] != 0);
}

/* ------------------------------------------------------------------ F-77: forks with more than three extents */

/* Fork t of file f has n[f][t] extents of one block; block numbers on the volume are all different. */
typedef struct {
    int n[2][2];
} shape;

static uint16_t block_of(int f, int t, int i) { return (uint16_t)(100 + f * 1000 + t * 500 + i); }

static void fragmented(const shape *s)
{
    int f, t, i, j;
    world();
    for (f = 0; f < 2; f++)
        for (t = 0; t < 2; t++) {
            int n = s->n[f][t];
            uint32_t at = rec(f) + (t ? 0x56u : 0x4Au);
            w32(rec(f) + (t ? 0x24u : 0x1Au), (uint32_t)n * BS);
            w32(rec(f) + (t ? 0x28u : 0x1Eu), (uint32_t)n * BS);
            for (i = 0; i < 3; i++) {
                w16(at + 4u * (uint32_t)i, i < n ? block_of(f, t, i) : 0u);
                w16(at + 4u * (uint32_t)i + 2u, i < n);
            }
            for (i = 3; i < n; i += 3) {
                xrec *x = &tree[ntree++];
                x->id = cnid[f];
                x->fork = t ? 0xFF : 0;
                x->start = (uint16_t)i;
                for (j = 0; j < 3 && i + j < n; j++) {
                    x->data[4 * j] = (uint8_t)(block_of(f, t, i + j) >> 8);
                    x->data[4 * j + 1] = (uint8_t)block_of(f, t, i + j);
                    x->data[4 * j + 3] = 1;
                }
            }
        }
    /* key order */
    for (i = 1; i < ntree; i++)
        for (j = i; j > 0 && xorder(&tree[j], &tree[j - 1]) < 0; j--) {
            xrec x = tree[j];
            tree[j] = tree[j - 1];
            tree[j - 1] = x;
        }
}

/* 1 if fork t of file f is exactly the blocks that file `from` had, and nothing else is under its number. */
static int holds(const shape *s, int f, int t, int from)
{
    uint32_t at = rec(f) + (t ? 0x56u : 0x4Au);
    uint32_t len = r32(rec(f) + (t ? 0x28u : 0x1Eu));
    int n = s->n[from][t], have = 0, i, j, records = 0;
    if (len != (uint32_t)n * BS || r32(rec(f) + (t ? 0x24u : 0x1Au)) != len)
        return 0;
    for (i = 0; i < 3; i++)
        for (j = 0; j < (int)r16(at + 4u * (uint32_t)i + 2u); j++, have++)
            if (have >= n || r16(at + 4u * (uint32_t)i) + (uint32_t)j != block_of(from, t, have))
                return 0;
    while (have < n) {
        const xrec *x = NULL;
        for (i = 0; i < ntree; i++)
            if (tree[i].id == cnid[f] && tree[i].fork == (t ? 0xFF : 0) && tree[i].start == have)
                x = &tree[i];
        if (!x)
            return 0;
        records++;
        for (j = 0; j < 3 && have < n; j++, have++)
            if ((uint16_t)(x->data[4 * j] << 8 | x->data[4 * j + 1]) != block_of(from, t, have) ||
                x->data[4 * j + 3] != 1)
                return 0;
    }
    for (i = 0; i < ntree; i++)
        if (tree[i].id == cnid[f] && tree[i].fork == (t ? 0xFF : 0))
            records--;
    return records == 0;
}

static int all_hold(const shape *s, int swapped)
{
    int f, t, ok = 1;
    for (f = 0; f < 2; f++)
        for (t = 0; t < 2; t++)
            ok &= holds(s, f, t, swapped ? !f : f);
    return ok;
}

/* One exchange, then a second: the contents change places and come back. */
static int extents_case(const shape *s)
{
    int bad = 0;
    fragmented(s);
    bad += !all_hold(s, 0);
    bad += exchange() != 0;
    bad += !all_hold(s, 1) || pool_used || tree_dirty || flushes_wrong() || (tree_touched && catalog_dirty);
    tree_touched = tree_tried = 0;
    memset(flushed, 0, sizeof flushed);
    bad += exchange() != 0;
    bad += !all_hold(s, 0) || pool_used || tree_dirty || flushes_wrong() || (tree_touched && catalog_dirty);
    return bad;
}

/* The second catalog record cannot be written: the first is put back, the extents too. */
static int extents_second_write(const shape *s)
{
    fragmented(s);
    fail_replace = 2;
    return (exchange() != ERR_IO) +
           (!all_hold(s, 0) || pool_used || tree_dirty || flushes_wrong() || (tree_touched && catalog_dirty));
}

/* Each call that can fail, failing in turn: an error, and both files as before. The flush is the exception: it comes
 * after the files have changed places and its result is not used. A changed tree is flushed either way, and the
 * catalog after it. */
static int extents_errors(const shape *s, int *points)
{
    int bad = 0, k;
    for (k = 1; k < 2000; k++) {
        int err;
        fragmented(s);
        fail_call = k;
        err = exchange();
        if (!failed_call) {
            bad += err != 0 || !all_hold(s, 1);
            break;
        }
        if (flush_failed) {
            bad += err != 0 || !all_hold(s, 1) || pool_used || flushes_wrong();
            continue;
        }
        bad += err == 0 || !all_hold(s, 0) || pool_used || tree_dirty || flushes_wrong() ||
               (tree_touched && catalog_dirty);
        if (err == 0 || !all_hold(s, 0) || tree_dirty)
            printf("  call %d: err %d, both as before %d, unflushed %d\n", k, err, all_hold(s, 0), tree_dirty);
    }
    *points = k - 1;
    return bad;
}

static void load(const ch_buf *pef);

/* moves: the extents operation is in; alone: without the F-76 operation */
static void extents_tests(const ch_buf *p, int moves, int alone)
{
    static const shape shapes[] = {
        { { { 0, 0 }, { 0, 0 } } }, { { { 3, 3 }, { 3, 3 } } }, { { { 4, 0 }, { 0, 0 } } },
        { { { 0, 0 }, { 4, 0 } } }, { { { 8, 2 }, { 1, 1 } } }, { { { 2, 2 }, { 8, 0 } } },
        { { { 33, 0 }, { 33, 0 } } }, { { { 33, 30 }, { 8, 34 } } }, { { { 0, 4 }, { 0, 4 } } },
        { { { 30, 0 }, { 5, 0 } } }, { { { 90, 45 }, { 60, 75 } } },
    };
    const char *which = alone ? "F-77 only" : moves ? "F-76 and F-77" : "F-76 only";
    int i, points, bad, n = (int)(sizeof shapes / sizeof shapes[0]);
    load(p);
    stub_from = first_code_len; /* new code is appended, in either order */
    for (i = 0; i < n; i++) {
        const shape *s = &shapes[i];
        int over = s->n[0][0] > 3 || s->n[0][1] > 3 || s->n[1][0] > 3 || s->n[1][1] > 3;
        bad = extents_case(s);
        printf("%s: extents %d/%d and %d/%d: %d fault(s)\n", which, s->n[0][0], s->n[0][1], s->n[1][0],
               s->n[1][1], bad);
        check(moves || !over ? bad == 0 : bad != 0, "extents after one and two exchanges", which);
    }
    if (!moves)
        return;
    for (i = 0; i < n; i++)
        check(extents_second_write(&shapes[i]) == 0, "the second record not written, extents", which);
    bad = extents_errors(&shapes[7], &points);
    printf("%s: %d failing calls one at a time: %d fault(s)\n", which, points, bad);
    check(bad == 0 && points > 60, "every failing call leaves both files as before", which);
    bad = extents_errors(&shapes[4], &points);
    check(bad == 0, "every failing call, one file only", which);
    /* the extents file has too few free nodes: refused before anything changes */
    fragmented(&shapes[6]);
    free_nodes = 3;
    check(exchange() != 0 && all_hold(&shapes[6], 0) && !pool_used && ntree == 20 && !flushed[0],
          "too few free nodes", which);
    /* more records than the code holds: refused before anything changes */
    {
        int k;
        fragmented(&shapes[1]);
        for (k = 0; k < 2; k++)
            w16(rec(k) + 0x4Au + 10u, 1);
        for (k = 0; k < 1030; k++) {
            tree[k].id = cnid[0];
            tree[k].start = (uint16_t)(3 + 3 * k);
        }
        ntree = 1030;
        check(exchange() != 0 && !pool_used && ntree == 1030 && tree[0].id == cnid[0] && tree[1029].id == cnid[0] &&
                  replaces == 0 && !flushed[0],
              "more records than the code holds", which);
    }
}

static void load(const ch_buf *pef)
{
    uint32_t off = (uint32_t)pef->p[60] << 24 | (uint32_t)pef->p[61] << 16 | (uint32_t)pef->p[62] << 8 | pef->p[63];
    uint32_t len = (uint32_t)pef->p[56] << 24 | (uint32_t)pef->p[57] << 16 | (uint32_t)pef->p[58] << 8 | pef->p[59];
    if (len >= DATA || (size_t)off + len > pef->len)
        die("code section", len);
    memset(mem, 0, sizeof mem);
    memcpy(mem, pef->p + off, len);
    code_len = len;
}

int main(int argc, char **argv)
{
    static ch_hfs v;
    static ch_buf img, ct, fork, patched, again, moved, other, alone;
    const ch_hfs_file *ent;
    ch_hfs_file *files = NULL;
    size_t n_files;
    int pass;

    if (argc != 2) {
        fprintf(stderr, "usage: %s <image without the F-76/F-77 repairs, e.g. copland_b2_outer_banks.img>\n", argv[0]);
        return 2;
    }
    ch_hfs_open(argv[1], &v);
    if (ch_read_file(argv[1], &img) != 0)
        return 2;
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    ent = ch_hfs_find(files, n_files, ":System Libraries:HFSFileSystem");
    if (!ent)
        return 2;
    ch_hfs_read_fork_buf(&v, &img, ent->d_exts, ent->d_lg_len, &fork);
    ch_buf_put(&patched, fork.p, fork.len);
    load(&fork);
    first_code_len = code_len;
    ch_stage4b_test_hfs_exchange(&patched);
    if (patched.len == fork.len) { /* nothing was added: there is no unpatched code to compare with */
        fprintf(stderr, "%s: HFSFileSystem already carries the exchange repair (F-76/F-77); "
                        "give an image without it, e.g. copland_b2_outer_banks.img\n", argv[1]);
        return 2;
    }
    ch_buf_put(&again, patched.p, patched.len);
    ch_stage4b_test_hfs_exchange(&again);
    check(again.len == patched.len && memcmp(again.p, patched.p, again.len) == 0,
          "a second run leaves the patched file as it is", "patched");
    ch_buf_put(&moved, patched.p, patched.len);
    ch_stage4b_test_hfs_extents(&moved);
    ch_buf_free(&again);
    ch_buf_put(&again, moved.p, moved.len);
    ch_stage4b_test_hfs_extents(&again);
    ch_stage4b_test_hfs_exchange(&again);
    check(again.len == moved.len && memcmp(again.p, moved.p, again.len) == 0,
          "second runs of both operations leave the file as it is", "both");
    ch_buf_put(&other, fork.p, fork.len); /* the other order */
    ch_stage4b_test_hfs_extents(&other);
    ch_stage4b_test_hfs_exchange(&other);
    check(other.len == moved.len, "both orders give the same size", "both");

    for (pass = 0; pass < 2; pass++) {
        /* On the image as it is (pass 0) each case must find the fault; patched (pass 1) none. */
        const ch_buf *p = pass ? &patched : &fork;
        const char *which = pass ? "patched" : "unpatched";
        int got[9], i;
        static const char *const name[9] = {
            "closed forks read after the exchange", "a part block at the end", "exchanged three times",
            "references open during the exchange", "a fork with unwritten changes",
            "a write after the exchange", "an I/O error before the swap", "the second record not written",
            "the second file's forks open"
        };
        load(p);
        stub_from = pass ? 0x62ACu + (r32(0x62ACu) & 0x03FFFFFCu) : code_len; /* where the entry's call goes */
        got[0] = case_closed();
        got[1] = case_part_block();
        got[2] = case_thrice();
        got[3] = case_open();
        got[4] = case_dirty();
        got[5] = case_write_after();
        got[6] = case_flush_error(0);
        got[7] = case_replace_error();
        got[8] = case_dirty_b();
        for (i = 0; i < 9; i++) {
            printf("%s: %-40s %d fault(s)\n", which, name[i], got[i]);
            if (pass)
                check(got[i] == 0, name[i], which);
            else
                check(got[i] != 0, name[i], which);
        }
        if (pass)
            check(case_flush_error(1) == 0, "no memory for a fork block: nothing is swapped", which);
    }

    extents_tests(&patched, 0, 0);
    extents_tests(&moved, 1, 0);
    extents_tests(&other, 1, 0);
    ch_buf_put(&alone, fork.p, fork.len); /* the extents operation without F-76: it puts the first record back */
    ch_stage4b_test_hfs_extents(&alone);
    extents_tests(&alone, 1, 1);
    load(&alone);
    stub_from = first_code_len;
    check(case_replace_error_records() == 0, "the second record not written, three extents", "F-77 only");

    ch_hfs_free_catalog(files, n_files);
    printf("test_goldenpatch_hfs_exchange: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
